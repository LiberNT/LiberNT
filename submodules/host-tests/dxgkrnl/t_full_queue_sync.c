/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Work, a wait or a signal behind a full queue is held back until there is room instead of failing
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "drivers/directx/dxgkrnl/context_order.c"
#include <hostrt.h>

#define FULL_DEPTH 32

typedef enum _QUEUE_END
{
    QueueDrains,
    QueueLosesDevice,
    QueueLosesContext,
    QueueLosesThread
} QUEUE_END;

static DXGKRNL_ADAPTER Adapter;
static DXGKRNL_DEVICE Device;
static DXGKRNL_PROCESS Process;
static DXGKRNL_CONTEXT Context;
static ULONG SlicesUntilEnd, RoomWaits, Admitted;
static ULONG Queued;
static ULONG WorkAdmitted, Transactions;
static BOOLEAN Full, Terminating, TransactionOpen;
static QUEUE_END End;

PETHREAD NTAPI PsGetCurrentThread(VOID) { return (PETHREAD)(ULONG_PTR)0x1000; }
BOOLEAN NTAPI PsIsThreadTerminating(PETHREAD Thread) { return Terminating; }
DPT_SCOPE DxgPresentTraceProducerBegin(PDXGKRNL_CONTEXT C, ULONG Stage) { DPT_SCOPE Scope; RtlZeroMemory(&Scope, sizeof(Scope)); return Scope; }
VOID DxgPresentTraceProducerEnd(DPT_SCOPE Scope, NTSTATUS Status) { }
DPT_SCOPE DxgPresentTraceContextBegin(ULONG Pid) { DPT_SCOPE Scope; RtlZeroMemory(&Scope, sizeof(Scope)); return Scope; }
HANDLE NTAPI PsGetProcessId(PEPROCESS P) { return (HANDLE)(ULONG_PTR)4; }

NTSTATUS NTAPI
KeWaitForSingleObject(PVOID Object, KWAIT_REASON Reason, KPROCESSOR_MODE Mode, BOOLEAN Alertable, PLARGE_INTEGER Timeout)
{
    if (Object == &Context.StreamAdmissionMutex)
    {
        HOST_CHECK(Context.StreamAdmissionMutex.Header.SignalState == 1);
        Context.StreamAdmissionMutex.Header.SignalState = 0;
        return STATUS_SUCCESS;
    }
    HOST_CHECK(Object == &Context.StreamRoomEvent || Object == &Adapter.FenceProgressEvent);
    HOST_CHECK(!TransactionOpen);
    HOST_CHECK(Context.StreamAdmissionMutex.Header.SignalState == 1);
    HOST_CHECK_MSG(Timeout != NULL && Timeout->QuadPart < 0, "a wait for room cannot notice that its thread is being ended");
    HOST_CHECK(RoomWaits < 64);
    RoomWaits++;
    if (SlicesUntilEnd != 0)
    {
        SlicesUntilEnd--;
        HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)-Timeout->QuadPart);
        return STATUS_TIMEOUT;
    }
    switch (End)
    {
        case QueueDrains:
            Full = FALSE;
            if (Queued != 0)
                Queued = FULL_DEPTH - 1;
            if (Context.StreamFixedFenceCount == FULL_DEPTH)
                Context.StreamFixedFenceCount--;
            return STATUS_SUCCESS;
        case QueueLosesDevice:
            Device.ExecutionState = D3DKMT_DEVICEEXECUTION_RESET;
            break;
        case QueueLosesContext:
            Context.Destroying = 1;
            break;
        case QueueLosesThread:
            Terminating = TRUE;
            break;
    }
    HostSetInterruptTime(KeQueryInterruptTime() + (ULONGLONG)-Timeout->QuadPart);
    return STATUS_TIMEOUT;
}

LONG NTAPI
KeReleaseMutex(PKMUTEX Mutex, BOOLEAN Wait)
{
    HOST_CHECK(Mutex == &Context.StreamAdmissionMutex);
    HOST_CHECK(Mutex->Header.SignalState == 0);
    Mutex->Header.SignalState = 1;
    return 0;
}

NTSTATUS DxgkContextSyncCapture(PDXGKRNL_DEVICE D, PEPROCESS P, KPROCESSOR_MODE M, DXGK_CONTEXT_SYNC_OPERATION O, const D3DKMT_HANDLE *H, ULONG N, ULONG F, UINT64 V, CONST UINT64 *A, PDXGKRNL_CONTEXT_SYNC_CAPTURE C) { RtlZeroMemory(C, sizeof(*C)); return STATUS_SUCCESS; }
VOID DxgkContextSyncRelease(PDXGKRNL_CONTEXT_SYNC_CAPTURE C) { }
NTSTATUS DxgkContextSyncAdmitWaitState(PDXGKRNL_CONTEXT_SYNC_CAPTURE C) { return STATUS_SUCCESS; }
VOID DxgkContextSyncCancelWaitState(PDXGKRNL_CONTEXT_SYNC_CAPTURE C) { }
NTSTATUS DxgkContextSyncAdmitFenceValues(PDXGKRNL_CONTEXT_SYNC_CAPTURE C) { return STATUS_SUCCESS; }
VOID DxgkContextSyncAdmitSignalState(PDXGKRNL_CONTEXT_SYNC_CAPTURE C) { }
VOID DxgkDeviceWorkCoreInitializeIdleItem(PDXGK_DEVICE_WORK_ITEM I, PDXGK_DEVICE_WORK_LEDGER L) { }
NTSTATUS DxgkDeviceWorkCoreActivate(PDXGK_DEVICE_WORK_ITEM I) { return STATUS_SUCCESS; }
VOID DxgkDeviceWorkCoreComplete(PDXGK_DEVICE_WORK_ITEM I) { }
BOOLEAN DxgkReferenceContext(PDXGKRNL_CONTEXT C) { C->ReferenceCount++; return TRUE; }
VOID DxgkDereferenceContext(PDXGKRNL_CONTEXT C) { HOST_CHECK(C->ReferenceCount > 1); C->ReferenceCount--; }

static NTSTATUS NTAPI
Admit(PULONGLONG Sequence)
{
    if (Full && Queued == 0)
        return STATUS_DEVICE_BUSY;
    *Sequence = ++Admitted;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
AdmitWait(DXGMMS2_ADAPTER_HANDLE A, DXGMMS2_CONTEXT_STREAM_HANDLE S, const DXGMMS2_ADMIT_CONTEXT_WAIT_V1 *Info, PULONGLONG Sequence)
{
    return Admit(Sequence);
}

static NTSTATUS NTAPI
AdmitSignal(DXGMMS2_ADAPTER_HANDLE A, const DXGMMS2_ADMIT_CONTEXT_SIGNAL_V1 *Info, PULONGLONG Transaction)
{
    *Transaction = 1;
    return Admit(&Info->Sequences[0]);
}

static NTSTATUS NTAPI
AdmitWork(DXGMMS2_ADAPTER_HANDLE A, DXGMMS2_CONTEXT_STREAM_HANDLE S, const DXGMMS2_ADMIT_CONTEXT_WORK_V1 *Info, PULONGLONG Sequence)
{
    WorkAdmitted++;
    return Admit(Sequence);
}

VOID VidSchReferenceContextOrderPacket(PVIDSCH_DMA_PACKET Packet) { }
VOID VidSchDereferenceContextOrderPacket(PVIDSCH_DMA_PACKET Packet) { }

BOOLEAN
DxgkBeginKmdTransactionPastMonitorPower(PDXGKRNL_ADAPTER A)
{
    HOST_CHECK(!TransactionOpen);
    TransactionOpen = TRUE;
    Transactions++;
    return TRUE;
}

VOID
DxgkEndKmdTransaction(PDXGKRNL_ADAPTER A)
{
    HOST_CHECK(TransactionOpen);
    TransactionOpen = FALSE;
}

NTSTATUS
DxgkYieldKmdTransactionForContextRoom(PDXGKRNL_ADAPTER A, PDXGKRNL_CONTEXT C, DXGK_CONTEXT_ORDER_ROOM Room, ULONGLONG Deadline, PBOOLEAN Held)
{
    NTSTATUS Status;

    DxgkEndKmdTransaction(A);
    *Held = FALSE;
    Status = DxgkContextOrderWaitForRoom(C, Room, Deadline);
    if (NT_SUCCESS(Status))
        *Held = DxgkBeginKmdTransactionPastMonitorPower(A);
    return Status;
}

static NTSTATUS NTAPI
QueryStream(DXGMMS2_ADAPTER_HANDLE A, DXGMMS2_CONTEXT_STREAM_HANDLE S, PDXGMMS2_CONTEXT_STREAM_SNAPSHOT_V1 Snapshot)
{
    Snapshot->QueueDepth = Queued != 0 ? DXGMMS2_CONTEXT_STREAM_MAX_GROWN_DEPTH : FULL_DEPTH;
    Snapshot->QueuedEntryCount = Queued != 0 ? Queued : Full ? FULL_DEPTH : 0;
    return STATUS_SUCCESS;
}

static NTSTATUS NTAPI
DrainStream(DXGMMS2_ADAPTER_HANDLE A, DXGMMS2_CONTEXT_STREAM_HANDLE S, PDXGMMS2_CONTEXT_RETIREMENT_V1 Records, ULONG Capacity, PULONG Count)
{
    *Count = 0;
    return STATUS_SUCCESS;
}

static VOID
Setup(ULONG Slices, QUEUE_END HowItEnds)
{
    PDXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface = &Adapter.Mms2ContextStreamInterface;

    RtlZeroMemory(&Adapter, sizeof(Adapter));
    RtlZeroMemory(&Device, sizeof(Device));
    RtlZeroMemory(&Context, sizeof(Context));
    Adapter.Mms2ContextStreamValid = 1;
    Interface->QueryContextStream = QueryStream;
    Interface->DrainRetirements = DrainStream;
    Interface->AdmitWait = AdmitWait;
    Interface->ResolveWait = (PVOID)(ULONG_PTR)1;
    Interface->AdmitSignal = AdmitSignal;
    Interface->AdmitWork = AdmitWork;
    Device.Adapter = &Adapter;
    Device.ProcessRecord = &Process;
    Device.ExecutionState = D3DKMT_DEVICEEXECUTION_ACTIVE;
    Context.Device = &Device;
    Context.Mms2ContextStream = (PVOID)(ULONG_PTR)0x2000;
    Context.StreamAdmissionMutex.Header.SignalState = 1;
    Context.StreamWorkerQueued = 2;
    InitializeListHead(&Context.StreamOperationList);
    HostSetInterruptTime(1000);
    SlicesUntilEnd = Slices;
    RoomWaits = 0;
    Admitted = 0;
    Context.ReferenceCount = 1;
    Full = TRUE;
    Queued = 0;
    Process.QueuedOrderBytes = 0;
    Terminating = FALSE;
    TransactionOpen = FALSE;
    Transactions = 0;
    WorkAdmitted = 0;
    End = HowItEnds;
}

static NTSTATUS
Send(BOOLEAN Signal)
{
    D3DKMT_HANDLE Fence = 0x40;
    PDXGKRNL_CONTEXT Contexts[1] = { &Context };

    if (Signal)
        return DxgkContextOrderAdmitSignal(Contexts, 1, DxgkContextSyncOperationSignal2, &Fence, 1, 0, 1, NULL, KernelMode);
    return DxgkContextOrderAdmitWait(&Context, DxgkContextSyncOperationWait2, &Fence, 1, 1, NULL, KernelMode);
}

static VOID
TestOne(BOOLEAN Signal)
{
    static const struct { QUEUE_END End; NTSTATUS Status; } Losses[] =
    {
        { QueueLosesDevice, STATUS_DEVICE_REMOVED },
        { QueueLosesContext, STATUS_DEVICE_REMOVED },
        { QueueLosesThread, STATUS_THREAD_IS_TERMINATING }
    };
    PCSTR Name = Signal ? "signal" : "wait";
    ULONG Slices, Index;
    NTSTATUS Status;

    for (Slices = 0; Slices <= 20; Slices++)
    {
        Setup(Slices, QueueDrains);
        Status = Send(Signal);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "a %s behind a queue that stays full for %u waits fails with 0x%08X", Name, Slices, (unsigned)Status);
        HOST_CHECK(Admitted == 1);
        HOST_CHECK(Context.ReferenceCount == 2);
        HOST_CHECK(Context.StreamAdmissionMutex.Header.SignalState == 1);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Losses); Index++)
    {
        Setup(3, Losses[Index].End);
        Status = Send(Signal);
        HOST_CHECK_MSG(Status == Losses[Index].Status, "a %s ends with 0x%08X", Name, (unsigned)Status);
        HOST_CHECK(RoomWaits == 4);
        HOST_CHECK(Admitted == 0);
        HOST_CHECK(Context.ReferenceCount == 1);
        HOST_CHECK(Context.StreamAdmissionMutex.Header.SignalState == 1);
    }
}

static VOID
TestProcessLimit(BOOLEAN Signal)
{
    DXGMMS2_CONTEXT_RETIREMENT_V1 Retirement;
    LONG64 One;

    Setup(3, QueueDrains);
    Queued = 1000;
    HOST_CHECK(Send(Signal) == STATUS_SUCCESS);
    HOST_CHECK(RoomWaits == 0);
    One = Process.QueuedOrderBytes;
    HOST_CHECK_MSG(One > (LONG64)sizeof(DXGKRNL_CONTEXT_SYNC_CAPTURE), "one entry is charged with %lld bytes", (long long)One);

    RtlZeroMemory(&Retirement, sizeof(Retirement));
    Retirement.Sequence = 1;
    Retirement.ClientTag = (ULONGLONG)(ULONG_PTR)CONTAINING_RECORD(Context.StreamOperationList.Flink, DXGK_CONTEXT_ORDER_MARKER, ContextEntry)->Operation;
    DxgkContextOrderRetire(&Context, &Retirement);
    HOST_CHECK(Process.QueuedOrderBytes == 0);
    HOST_CHECK(Context.ReferenceCount == 1);

    Setup(3, QueueDrains);
    Queued = 1000;
    Process.QueuedOrderBytes = DXGK_PROCESS_MAX_QUEUED_BYTES;
    HOST_CHECK(Send(Signal) == STATUS_SUCCESS);
    HOST_CHECK(RoomWaits == 4);
    HOST_CHECK(Admitted == 1);
    HOST_CHECK(Process.QueuedOrderBytes == DXGK_PROCESS_MAX_QUEUED_BYTES + One);

    Setup(3, QueueDrains);
    Queued = FULL_DEPTH - 1;
    Process.QueuedOrderBytes = DXGK_PROCESS_MAX_QUEUED_BYTES;
    HOST_CHECK(Send(Signal) == STATUS_SUCCESS);
    HOST_CHECK(RoomWaits == 0);
}

/* What a render call does: submit, and ask to be held back when that is refused */
static NTSTATUS
Render(PVIDSCH_DMA_PACKET Packet, NTSTATUS Refusal)
{
    BOOLEAN Held = DxgkBeginKmdTransactionPastMonitorPower(&Adapter);
    NTSTATUS Status;

    for (;;)
    {
        Status = Refusal == STATUS_DEVICE_BUSY && Full ? STATUS_DEVICE_BUSY : DxgkContextOrderCheckRoom(&Context, DxgkContextOrderRoomWork);
        if (NT_SUCCESS(Status))
        {
            Status = DxgkContextOrderAdmitPacket(&Context, Packet, DxgkContextOrderRoomWork);
            break;
        }
        HOST_CHECK(Status == STATUS_DEVICE_BUSY);
        Status = DxgkContextOrderHoldSubmission(&Adapter, &Context, Refusal, &Held);
        HOST_CHECK(Held == TransactionOpen);
        if (!NT_SUCCESS(Status))
            break;
        HOST_CHECK(Held);
    }
    if (Held)
        DxgkEndKmdTransaction(&Adapter);
    return Status;
}

static VOID
FillWithFixedFences(ULONG Slices, QUEUE_END HowItEnds)
{
    Setup(Slices, HowItEnds);
    Queued = FULL_DEPTH;
    Context.StreamFixedFenceCount = FULL_DEPTH;
}

static VOID
TestWork(NTSTATUS Refusal)
{
    static const struct { QUEUE_END End; NTSTATUS Status; } Losses[] =
    {
        { QueueLosesDevice, STATUS_DEVICE_REMOVED },
        { QueueLosesContext, STATUS_DEVICE_REMOVED },
        { QueueLosesThread, STATUS_THREAD_IS_TERMINATING }
    };
    DXGMMS2_CONTEXT_RETIREMENT_V1 Retirement;
    VIDSCH_DMA_PACKET Packet;
    ULONG Slices, Index;
    NTSTATUS Status;

    for (Slices = 0; Slices <= 20; Slices++)
    {
        FillWithFixedFences(Slices, QueueDrains);
        RtlZeroMemory(&Packet, sizeof(Packet));
        Packet.Context = &Context;
        Status = Render(&Packet, Refusal);
        HOST_CHECK_MSG(Status == STATUS_SUCCESS, "work behind a queue that stays full for %u waits fails with 0x%08X", Slices, (unsigned)Status);
        HOST_CHECK(WorkAdmitted == 1);
        HOST_CHECK(RoomWaits == Slices + 1);
        HOST_CHECK(Transactions == Slices + 2);
        HOST_CHECK(Context.StreamFixedFenceCount == FULL_DEPTH);

        RtlZeroMemory(&Retirement, sizeof(Retirement));
        Retirement.Sequence = 1;
        Retirement.ClientTag = (ULONGLONG)(ULONG_PTR)Packet.ContextOrderOperation;
        DxgkContextOrderRetire(&Context, &Retirement);
        HOST_CHECK(Context.StreamFixedFenceCount == FULL_DEPTH - 1);
        HOST_CHECK(Process.QueuedOrderBytes == 0);
    }
    for (Index = 0; Index < RTL_NUMBER_OF(Losses); Index++)
    {
        FillWithFixedFences(3, Losses[Index].End);
        RtlZeroMemory(&Packet, sizeof(Packet));
        Packet.Context = &Context;
        Status = Render(&Packet, Refusal);
        HOST_CHECK_MSG(Status == Losses[Index].Status, "work ends with 0x%08X", (unsigned)Status);
        HOST_CHECK(WorkAdmitted == 0);
        HOST_CHECK(!TransactionOpen);
        HOST_CHECK(Context.StreamFixedFenceCount == FULL_DEPTH);
    }
}

/* Only packets with a fixed fence fill a queue that is not virtual, and a present past admission never waits */
static VOID
TestFixedFences(VOID)
{
    VIDSCH_DMA_PACKET Packet;

    FillWithFixedFences(0, QueueDrains);
    HOST_CHECK(DxgkContextOrderCheckRoom(&Context, DxgkContextOrderRoomWork) == STATUS_DEVICE_BUSY);
    HOST_CHECK(DxgkContextOrderCheckRoom(&Context, DxgkContextOrderRoomSync) == STATUS_SUCCESS);
    HOST_CHECK(DxgkContextOrderCheckRoom(&Context, DxgkContextOrderRoomPresent) == STATUS_SUCCESS);
    HOST_CHECK(Send(FALSE) == STATUS_SUCCESS);
    HOST_CHECK(Send(TRUE) == STATUS_SUCCESS);
    HOST_CHECK(Context.StreamFixedFenceCount == FULL_DEPTH);

    Process.QueuedOrderBytes = DXGK_PROCESS_MAX_QUEUED_BYTES;
    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Context = &Context;
    HOST_CHECK(DxgkContextOrderAdmitPacket(&Context, &Packet, DxgkContextOrderRoomPresent) == STATUS_SUCCESS);
    HOST_CHECK(Context.StreamFixedFenceCount == FULL_DEPTH + 1);
    HOST_CHECK(RoomWaits == 0);

    FillWithFixedFences(0, QueueDrains);
    Queued = 1000;
    Context.VirtualAddressing = TRUE;
    Context.StreamFixedFenceCount = 0;
    RtlZeroMemory(&Packet, sizeof(Packet));
    Packet.Context = &Context;
    HOST_CHECK(DxgkContextOrderAdmitPacket(&Context, &Packet, DxgkContextOrderRoomWork) == STATUS_SUCCESS);
    HOST_CHECK(Context.StreamFixedFenceCount == 0);
    HOST_CHECK(RoomWaits == 0);
}

int main(void)
{
    TestWork(STATUS_RETRY);
    TestWork(STATUS_DEVICE_BUSY);
    TestFixedFences();
    TestProcessLimit(FALSE);
    TestProcessLimit(TRUE);
    TestOne(FALSE);
    TestOne(TRUE);
    return HOST_CHECK_DONE();
}
