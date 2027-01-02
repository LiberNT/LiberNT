/*
 * PROJECT:     LiberNT WDDM DirectX Graphics Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     dxgmms2 ordered-context client retirement boundary
 */

#include "dxgkrnl_private.h"
#include "vidsch.h"

#define NDEBUG
#include <debug.h>

#define DXGK_CONTEXT_ORDER_OPERATION_SIGNATURE 'rOCX'
#define DXGK_CONTEXT_ORDER_OPERATION_TAG       'oOCX'
#define DXGK_CONTEXT_ORDER_DRAIN_BATCH          16
#define DXGK_CONTEXT_ORDER_TYPE_WORK            1
#define DXGK_CONTEXT_ORDER_TYPE_WAIT            2
#define DXGK_CONTEXT_ORDER_TYPE_SIGNAL          3
#define DXGK_CONTEXT_ORDER_TYPE_COMPLETION      4
#define DXGK_CONTEXT_ORDER_MAX_RETIRE_SIGNALS   4

typedef struct _DXGK_CONTEXT_ORDER_OPERATION DXGK_CONTEXT_ORDER_OPERATION, *PDXGK_CONTEXT_ORDER_OPERATION;

typedef struct _DXGK_CONTEXT_ORDER_MARKER
{
    LIST_ENTRY ContextEntry;
    PDXGKRNL_CONTEXT Context;
    PDXGK_CONTEXT_ORDER_OPERATION Operation;
    ULONGLONG Sequence;
} DXGK_CONTEXT_ORDER_MARKER, *PDXGK_CONTEXT_ORDER_MARKER;

typedef VOID (*PDXGK_CONTEXT_ORDER_RETIRE_CALLBACK)(_Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation, _In_ const DXGMMS2_CONTEXT_RETIREMENT_V1 *Retirement);
typedef VOID (*PDXGK_CONTEXT_ORDER_RELEASE_CALLBACK)(_Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation);

struct _DXGK_CONTEXT_ORDER_OPERATION
{
    ULONG Signature;
    ULONG Type;
    volatile LONG RemainingRetirements;
    ULONG MarkerCount;
    NTSTATUS TerminalStatus;
    PVOID Payload;
    PDXGK_CONTEXT_ORDER_RETIRE_CALLBACK RetireCallback;
    PDXGK_CONTEXT_ORDER_RELEASE_CALLBACK ReleaseCallback;
    PDXGK_CONTEXT_ORDER_COMPLETION_ROUTINE CompletionRoutine;
    PDXGK_CONTEXT_ORDER_COMPLETION_RELEASE_ROUTINE CompletionReleaseRoutine;
    DPT_SCOPE TraceStream;
    /* Signals that follow this work with nothing between them. They run when
     * the work retires, so later work need not wait behind a stream entry. */
    ULONG RetireSignalCount;
    PDXGKRNL_CONTEXT_SYNC_CAPTURE RetireSignals[DXGK_CONTEXT_ORDER_MAX_RETIRE_SIGNALS];
    DXGK_DEVICE_WORK_ITEM IdleItem;
    ULONG ChargedBytes;
    BOOLEAN FixedFence;
    DXGK_CONTEXT_ORDER_MARKER Markers[ANYSIZE_ARRAY];
};

static NTSTATUS DxgkpContextOrderCaptureInterface(_In_ PDXGKRNL_CONTEXT Context, _In_ BOOLEAN RequireAdmission, _Out_ DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 *Interface)
{
    PDXGKRNL_ADAPTER Adapter;

    if (Context == NULL || Context->Device == NULL || Context->Mms2ContextStream == NULL || Interface == NULL)
        return STATUS_INVALID_PARAMETER;
    Adapter = Context->Device->Adapter;
    if (RequireAdmission && InterlockedCompareExchange(&Adapter->Mms2ContextStreamValid, 0, 0) == 0)
        return STATUS_DEVICE_NOT_READY;
    KeMemoryBarrier();
    *Interface = Adapter->Mms2ContextStreamInterface;
    KeMemoryBarrier();
    if ((RequireAdmission && InterlockedCompareExchange(&Adapter->Mms2ContextStreamValid, 0, 0) == 0) || Interface->AdapterHandle != Adapter->Mms2Adapter || Interface->QueryContextStream == NULL || Interface->DrainRetirements == NULL)
        return STATUS_DEVICE_NOT_READY;
    return STATUS_SUCCESS;
}

static BOOLEAN DxgkpContextOrderMayQueue(_In_ PDXGKRNL_CONTEXT Context, _In_ const DXGMMS2_CONTEXT_STREAM_SNAPSHOT_V1 *Snapshot, _In_ DXGK_CONTEXT_ORDER_ROOM Room)
{
    const ULONG Queued = Snapshot->QueuedEntryCount + Snapshot->RetiredEntryCount;

    if (Queued >= Snapshot->QueueDepth)
        return FALSE;
    /* Held back at admission already; their caller holds the queue of the display source. */
    if (Room == DxgkContextOrderRoomPresent)
        return TRUE;
    if (Room == DxgkContextOrderRoomWork && !Context->VirtualAddressing &&
        ReadAcquire(&Context->StreamFixedFenceCount) >= VIDSCH_CONTEXT_QUEUE_DEPTH)
        return FALSE;
    return Queued < VIDSCH_CONTEXT_QUEUE_DEPTH ||
           ReadAcquire64(&Context->Device->ProcessRecord->QueuedOrderBytes) < DXGK_PROCESS_MAX_QUEUED_BYTES;
}

static NTSTATUS DxgkpContextOrderQueryRoom(_In_ PDXGKRNL_CONTEXT Context, _In_ const DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 *Interface, _In_ DXGK_CONTEXT_ORDER_ROOM Room)
{
    DXGMMS2_CONTEXT_STREAM_SNAPSHOT_V1 Snapshot;
    NTSTATUS Status;

    RtlZeroMemory(&Snapshot, sizeof(Snapshot));
    Snapshot.Size = DXGMMS2_CONTEXT_STREAM_SNAPSHOT_V1_SIZE;
    Snapshot.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    Status = Interface->QueryContextStream(Interface->AdapterHandle, Context->Mms2ContextStream, &Snapshot);
    if (!NT_SUCCESS(Status))
        return Status;
    return DxgkpContextOrderMayQueue(Context, &Snapshot, Room) ? STATUS_SUCCESS : STATUS_DEVICE_BUSY;
}

/* The caller holds the stream lock of a context that the operation is queued on. */
static VOID DxgkpContextOrderChargeLocked(_Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation, _In_ PDXGKRNL_CONTEXT Context, _In_ ULONG Bytes)
{
    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    ASSERT(Bytes <= MAXULONG - Operation->ChargedBytes);
    Operation->ChargedBytes += Bytes;
    InterlockedExchangeAdd64(&Context->Device->ProcessRecord->QueuedOrderBytes, Bytes);
}

static PDXGK_CONTEXT_ORDER_OPERATION DxgkpContextOrderAllocateOperation(_In_ ULONG Type, _In_ ULONG MarkerCount, _In_opt_ PVOID Payload, _In_opt_ PDXGK_CONTEXT_ORDER_RETIRE_CALLBACK RetireCallback, _In_opt_ PDXGK_CONTEXT_ORDER_RELEASE_CALLBACK ReleaseCallback)
{
    PDXGK_CONTEXT_ORDER_OPERATION Operation;
    SIZE_T AllocationSize;
    ULONG Index;

    if (MarkerCount == 0 || MarkerCount > DXGMMS2_CONTEXT_STREAM_MAX_BROADCAST_CONTEXTS)
        return NULL;
    if ((SIZE_T)MarkerCount > (MAXULONG_PTR - FIELD_OFFSET(DXGK_CONTEXT_ORDER_OPERATION, Markers)) / sizeof(DXGK_CONTEXT_ORDER_MARKER))
        return NULL;
    AllocationSize = FIELD_OFFSET(DXGK_CONTEXT_ORDER_OPERATION, Markers) + ((SIZE_T)MarkerCount * sizeof(DXGK_CONTEXT_ORDER_MARKER));
    Operation = ExAllocatePoolWithTag(NonPagedPool, AllocationSize, DXGK_CONTEXT_ORDER_OPERATION_TAG);
    if (Operation == NULL)
        return NULL;
    RtlZeroMemory(Operation, AllocationSize);
    Operation->Signature = DXGK_CONTEXT_ORDER_OPERATION_SIGNATURE;
    Operation->Type = Type;
    Operation->RemainingRetirements = MarkerCount;
    Operation->MarkerCount = MarkerCount;
    Operation->TerminalStatus = STATUS_SUCCESS;
    Operation->Payload = Payload;
    Operation->RetireCallback = RetireCallback;
    Operation->ReleaseCallback = ReleaseCallback;
    for (Index = 0; Index < MarkerCount; ++Index)
    {
        InitializeListHead(&Operation->Markers[Index].ContextEntry);
        Operation->Markers[Index].Operation = Operation;
    }
    return Operation;
}

static VOID DxgkpContextOrderFreeUnpublishedOperation(_Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation)
{
    ULONG Index;

    ASSERT(Operation != NULL && Operation->Signature == DXGK_CONTEXT_ORDER_OPERATION_SIGNATURE);
    for (Index = 0; Index < Operation->MarkerCount; ++Index)
    {
        if (Operation->Markers[Index].Context != NULL)
        {
            DxgkDereferenceContext(Operation->Markers[Index].Context);
            Operation->Markers[Index].Context = NULL;
        }
    }
    if (Operation->ReleaseCallback != NULL)
        Operation->ReleaseCallback(Operation);
    Operation->Signature = 0;
    ExFreePoolWithTag(Operation, DXGK_CONTEXT_ORDER_OPERATION_TAG);
}

static VOID NTAPI DxgkpContextOrderWorker(_In_ PVOID Parameter);

/* Miniport submission and its interrupt handlers need the scheduler thread's
 * stack. A GDI caller can already be deep in a software drawing operation. */
VOID DxgkContextOrderKickContext(_Inout_ PDXGKRNL_CONTEXT Context)
{
    PAGED_CODE();
    DxgkContextOrderScheduleReferenced(Context);
}


static VOID DxgkpContextOrderPublishMarker(_Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation, _In_ ULONG MarkerIndex, _Inout_ PDXGKRNL_CONTEXT Context, _In_ ULONGLONG Sequence)
{
    PDXGK_CONTEXT_ORDER_MARKER Marker = &Operation->Markers[MarkerIndex];
    ULONG Bytes = FIELD_OFFSET(DXGK_CONTEXT_ORDER_OPERATION, Markers) + Operation->MarkerCount * sizeof(DXGK_CONTEXT_ORDER_MARKER);
    KIRQL OldIrql;

    if (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WORK)
        Bytes += sizeof(VIDSCH_DMA_PACKET) + ((PVIDSCH_DMA_PACKET)Operation->Payload)->DriverPrivateDataSize;
    else if (Operation->Type != DXGK_CONTEXT_ORDER_TYPE_COMPLETION)
        Bytes += sizeof(DXGKRNL_CONTEXT_SYNC_CAPTURE);

    ASSERT(Marker->Context == Context && Marker->Sequence == 0 && Sequence != 0 && IsListEmpty(&Marker->ContextEntry));
    Marker->Sequence = Sequence;
    if (MarkerIndex == 0 && (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WAIT ||
                            Operation->Type == DXGK_CONTEXT_ORDER_TYPE_SIGNAL))
        Operation->TraceStream = DxgPresentTraceContextBegin(
            HandleToUlong(PsGetProcessId(Context->Device->ProcessRecord->Process)));
    KeAcquireSpinLock(&Context->StreamLock, &OldIrql);
    if (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WAIT)
        InterlockedIncrement(&Context->StreamWaitOperationCount);
    InsertTailList(&Context->StreamOperationList, &Marker->ContextEntry);
    if (MarkerIndex == 0)
        DxgkpContextOrderChargeLocked(Operation, Context, Bytes);
    if (Operation->FixedFence)
        InterlockedIncrement(&Context->StreamFixedFenceCount);
    KeReleaseSpinLock(&Context->StreamLock, OldIrql);
}

static NTSTATUS DxgkpContextOrderDrainRetirements(_Inout_ PDXGKRNL_CONTEXT Context, _In_ const DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 *Interface)
{
    DXGMMS2_CONTEXT_RETIREMENT_V1 Records[DXGK_CONTEXT_ORDER_DRAIN_BATCH];
    ULONG RetiredCount;
    ULONG TotalRetired = 0;
    ULONG Index;
    NTSTATUS Status;

    do
    {
        RetiredCount = 0;
        RtlZeroMemory(Records, sizeof(Records));
        Status = Interface->DrainRetirements(Interface->AdapterHandle, Context->Mms2ContextStream, Records, RTL_NUMBER_OF(Records), &RetiredCount);
        if (!NT_SUCCESS(Status) && Status != STATUS_MORE_ENTRIES)
            return Status;
        if (RetiredCount > RTL_NUMBER_OF(Records))
            return STATUS_DATA_ERROR;
        TotalRetired += RetiredCount;
        for (Index = 0; Index < RetiredCount; ++Index)
            DxgkContextOrderRetire(Context, &Records[Index]);
    } while (Status == STATUS_MORE_ENTRIES);
    if (TotalRetired != 0)
        KeSetEvent(&Context->StreamRoomEvent, IO_NO_INCREMENT, FALSE);
    return STATUS_SUCCESS;
}

static VOID DxgkpContextOrderWorkRetired(_Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation, _In_ const DXGMMS2_CONTEXT_RETIREMENT_V1 *Retirement)
{
    PVIDSCH_DMA_PACKET Packet = Operation->Payload;

    UNREFERENCED_PARAMETER(Retirement);
    if (Packet == NULL)
        return;
    InterlockedExchange(&Packet->ContextOrderState, VIDSCH_CONTEXT_ORDER_TERMINAL);
    InterlockedExchangePointer(&Packet->ContextOrderOperation, NULL);
}

static VOID DxgkpContextOrderReleaseWork(_Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation)
{
    PVIDSCH_DMA_PACKET Packet = Operation->Payload;

    Operation->Payload = NULL;
    if (Packet != NULL)
        VidSchDereferenceContextOrderPacket(Packet);
}

static VOID DxgkpContextOrderReleaseSync(_Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation)
{
    PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture = Operation->Payload;

    Operation->Payload = NULL;
    if (Capture == NULL)
        return;
    /* A CPU notification wakes its owner even if reset/teardown cancelled
     * prior work. It is not a successful GPU fence signal. Wait until every
     * broadcast marker has retired before releasing a cancelled event. */
    if (!NT_SUCCESS(Operation->TerminalStatus) && Capture->EnqueueEvent != NULL &&
        InterlockedCompareExchange(&Capture->Executed, 0, 0) == 0)
        KeSetEvent(Capture->EnqueueEvent, IO_NO_INCREMENT, FALSE);
    else if (!NT_SUCCESS(Operation->TerminalStatus))
        DxgkContextSyncAbandonSignal(Capture);
    DxgkContextSyncRelease(Capture);
    ExFreePoolWithTag(Capture, DXGK_CONTEXT_ORDER_OPERATION_TAG);
}

/* The caller holds the admission mutex of every context, and the contexts are
 * sorted. The stream locks order the attachment against retirement, which
 * unlinks a marker under its lock before it reads the attachments. */
static BOOLEAN DxgkpContextOrderAttachRetireSignal(_In_reads_(ContextCount) PDXGKRNL_CONTEXT const *SortedContexts, _In_ ULONG ContextCount, _In_ PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture)
{
    PDXGK_CONTEXT_ORDER_OPERATION Operations[DXGMMS2_CONTEXT_STREAM_MAX_BROADCAST_CONTEXTS];
    BOOLEAN Eligible = TRUE;
    ULONG AttachCount = 0;
    ULONG Index;
    KIRQL OldIrql;

    ASSERT(ContextCount != 0);
    ASSERT(ContextCount <= DXGMMS2_CONTEXT_STREAM_MAX_BROADCAST_CONTEXTS);
    KeRaiseIrql(DISPATCH_LEVEL, &OldIrql);
    for (Index = 0; Index < ContextCount; ++Index)
    {
        ASSERT(Index == 0 || (ULONG_PTR)SortedContexts[Index - 1] < (ULONG_PTR)SortedContexts[Index]);
        KeAcquireSpinLockAtDpcLevel(&SortedContexts[Index]->StreamLock);
    }
    for (Index = 0; Index < ContextCount && Eligible; ++Index)
    {
        PLIST_ENTRY List = &SortedContexts[Index]->StreamOperationList;
        PDXGK_CONTEXT_ORDER_OPERATION Operation;

        /* A context with nothing outstanding has reached the signal already. */
        if (IsListEmpty(List))
            continue;
        /* Entries retire in order, so the newest one stands for all before
         * it. A signal or a completion has no room for an attachment. */
        Operation = CONTAINING_RECORD(List->Blink, DXGK_CONTEXT_ORDER_MARKER, ContextEntry)->Operation;
        Eligible = (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WORK ||
                    Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WAIT) &&
                   Operation->Payload != NULL &&
                   Operation->RetireSignalCount < DXGK_CONTEXT_ORDER_MAX_RETIRE_SIGNALS;
        if (Eligible)
            Operations[AttachCount++] = Operation;
    }
    Eligible = Eligible && AttachCount != 0;
    if (Eligible)
    {
        /* Retirement owns and frees the capture once these locks drop. */
        Capture->PendingRetirements = (LONG)AttachCount;
        Capture->RetirementCancelled = 0;
        DxgkContextSyncAdmitSignalState(Capture);
        for (Index = 0; Index < AttachCount; ++Index)
            Operations[Index]->RetireSignals[Operations[Index]->RetireSignalCount++] = Capture;
        DxgkpContextOrderChargeLocked(Operations[0], SortedContexts[0], sizeof(*Capture));
    }
    for (Index = ContextCount; Index != 0; --Index)
        KeReleaseSpinLockFromDpcLevel(&SortedContexts[Index - 1]->StreamLock);
    KeLowerIrql(OldIrql);
    return Eligible;
}

/* Matches a stream signal: it follows completed work whatever that work's
 * status, while a cancelled or stopping stream only releases a CPU waiter.
 * Every caller owns the admission mutex and not the device mutex. */
static VOID DxgkpContextOrderRunRetireSignals(_Inout_ PDXGKRNL_CONTEXT Context, _Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation, _In_ NTSTATUS TerminalStatus)
{
    ULONG Index;

    for (Index = 0; Index < Operation->RetireSignalCount; ++Index)
    {
        PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture = Operation->RetireSignals[Index];
        PDXGKRNL_DEVICE WakeDevice;
        LONG Pending;

        Operation->RetireSignals[Index] = NULL;
        if (TerminalStatus == STATUS_CANCELLED ||
            TerminalStatus == STATUS_DEVICE_REMOVED ||
            InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0)
        {
            InterlockedExchange(&Capture->RetirementCancelled, 1);
        }
        Pending = InterlockedDecrement(&Capture->PendingRetirements);
        ASSERT(Pending >= 0);
        if (Pending != 0)
            continue;
        WakeDevice = Capture->Device;
        if (InterlockedCompareExchange(&Capture->RetirementCancelled, 0, 0) == 0)
        {
            if (WakeDevice != NULL && !DxgkReferenceDevice(WakeDevice))
                WakeDevice = NULL;
            (VOID)DxgkContextSyncExecute(Capture);
            if (WakeDevice != NULL)
            {
                DxgkContextOrderWakeDevice(WakeDevice);
                DxgkDereferenceDevice(WakeDevice);
            }
        }
        else if (Capture->EnqueueEvent != NULL &&
                 InterlockedCompareExchange(&Capture->Executed, 0, 0) == 0)
        {
            KeSetEvent(Capture->EnqueueEvent, IO_NO_INCREMENT, FALSE);
        }
        else
        {
            DxgkContextSyncAbandonSignal(Capture);
        }
        DxgkContextSyncRelease(Capture);
        ExFreePoolWithTag(Capture, DXGK_CONTEXT_ORDER_OPERATION_TAG);
    }
    Operation->RetireSignalCount = 0;
}

static VOID
DxgkpContextOrderReleaseCompletion(
    _Inout_ PDXGK_CONTEXT_ORDER_OPERATION Operation)
{
    PVOID CallbackContext = Operation->Payload;

    Operation->Payload = NULL;
    if (CallbackContext != NULL && Operation->CompletionReleaseRoutine != NULL)
    {
        Operation->CompletionReleaseRoutine(CallbackContext,
                                             Operation->TerminalStatus);
    }
}

VOID DxgkContextOrderWakeDevice(_Inout_ PDXGKRNL_DEVICE Device)
{
    PLIST_ENTRY Entry;

    if (Device == NULL)
        return;
    ExAcquireFastMutex(&Device->DeviceMutex);
    for (Entry = Device->ContextListHead.Flink; Entry != &Device->ContextListHead; Entry = Entry->Flink)
    {
        PDXGKRNL_CONTEXT Context = CONTAINING_RECORD(Entry, DXGKRNL_CONTEXT, ContextListEntry);

        if (InterlockedCompareExchange(&Context->StreamWaitOperationCount, 0, 0) != 0)
            DxgkContextOrderScheduleReferenced(Context);
    }
    ExReleaseFastMutex(&Device->DeviceMutex);
}

VOID DxgkContextOrderKickAdapter(_Inout_ PDXGKRNL_ADAPTER Adapter)
{
    PLIST_ENTRY DeviceEntry, Entry;

    PAGED_CODE();
    ASSERT(Adapter != NULL);
    (VOID)KeWaitForSingleObject(&Adapter->AdapterMutex, Executive, KernelMode, FALSE, NULL);
    for (DeviceEntry = Adapter->DeviceListHead.Flink; DeviceEntry != &Adapter->DeviceListHead; DeviceEntry = DeviceEntry->Flink)
    {
        PDXGKRNL_DEVICE Device = CONTAINING_RECORD(DeviceEntry, DXGKRNL_DEVICE, DeviceListEntry);

        ExAcquireFastMutex(&Device->DeviceMutex);
        for (Entry = Device->ContextListHead.Flink; Entry != &Device->ContextListHead; Entry = Entry->Flink)
            DxgkContextOrderScheduleReferenced(CONTAINING_RECORD(Entry, DXGKRNL_CONTEXT, ContextListEntry));
        ExReleaseFastMutex(&Device->DeviceMutex);
    }
    KeReleaseMutex(&Adapter->AdapterMutex, FALSE);
}

static VOID NTAPI DxgkpContextOrderDeviceWakeWorker(_In_ PVOID Parameter)
{
    PDXGKRNL_DEVICE Device = Parameter;

    /* Cleared first: a publish that lands during the wake must queue another. */
    InterlockedExchange(&Device->StreamWakeQueued, 0);
    DxgkContextOrderWakeDevice(Device);
    DxgkDereferenceDevice(Device);
}

VOID DxgkContextOrderQueueDeviceWake(_Inout_ PDXGKRNL_DEVICE Device)
{
    if (Device == NULL || InterlockedCompareExchange(&Device->StreamWakeQueued, 1, 0) != 0)
        return;
    if (!DxgkReferenceDevice(Device))
    {
        InterlockedExchange(&Device->StreamWakeQueued, 0);
        return;
    }
    ExInitializeWorkItem(&Device->StreamWakeWorkItem, DxgkpContextOrderDeviceWakeWorker, Device);
    ExQueueWorkItem(&Device->StreamWakeWorkItem, CriticalWorkQueue);
}

static BOOLEAN DxgkpContextOrderFindNextMarker(_In_ PDXGKRNL_CONTEXT Context, _In_ ULONGLONG Sequence, _Out_ PDXGK_CONTEXT_ORDER_MARKER *Marker)
{
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    *Marker = NULL;
    KeAcquireSpinLock(&Context->StreamLock, &OldIrql);
    for (Entry = Context->StreamOperationList.Flink; Entry != &Context->StreamOperationList; Entry = Entry->Flink)
    {
        PDXGK_CONTEXT_ORDER_MARKER Candidate = CONTAINING_RECORD(Entry, DXGK_CONTEXT_ORDER_MARKER, ContextEntry);

        if (Candidate->Sequence == Sequence)
        {
            *Marker = Candidate;
            break;
        }
    }
    KeReleaseSpinLock(&Context->StreamLock, OldIrql);
    return *Marker != NULL;
}

static BOOLEAN DxgkpContextOrderCompleteOneWork(_Inout_ PDXGKRNL_CONTEXT Context, _In_ const DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 *Interface)
{
    PDXGK_CONTEXT_ORDER_OPERATION Operation = NULL;
    PVIDSCH_DMA_PACKET Packet = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    NTSTATUS CompletionStatus = STATUS_SUCCESS;

    KeAcquireSpinLock(&Context->StreamLock, &OldIrql);
    for (Entry = Context->StreamOperationList.Flink; Entry != &Context->StreamOperationList; Entry = Entry->Flink)
    {
        PDXGK_CONTEXT_ORDER_MARKER Marker = CONTAINING_RECORD(Entry, DXGK_CONTEXT_ORDER_MARKER, ContextEntry);

        if (Marker->Operation->Type != DXGK_CONTEXT_ORDER_TYPE_WORK)
            continue;
        Packet = Marker->Operation->Payload;
        if (Packet != NULL && InterlockedCompareExchange(&Packet->ContextOrderState, 0, 0) == VIDSCH_CONTEXT_ORDER_SUBMITTED && InterlockedCompareExchange(&Packet->ContextOrderCompletionPending, 0, 1) == 1)
        {
            Operation = Marker->Operation;
            CompletionStatus = Packet->ContextOrderCompletionStatus;
            break;
        }
        Packet = NULL;
    }
    KeReleaseSpinLock(&Context->StreamLock, OldIrql);
    if (Operation == NULL || Packet == NULL)
        return FALSE;
    CompletionStatus = Interface->CompleteWork(Interface->AdapterHandle, Context->Mms2ContextStream, Packet->ContextOrderSequence, CompletionStatus);
    if (NT_SUCCESS(CompletionStatus) || CompletionStatus == STATUS_ALREADY_COMPLETE)
        return TRUE;
    InterlockedExchange(&Packet->ContextOrderCompletionPending, 1);
    return FALSE;
}

static BOOLEAN DxgkpContextOrderResubmitOneWork(_Inout_ PDXGKRNL_CONTEXT Context)
{
    PVIDSCH_DMA_PACKET Packet = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Context->StreamLock, &OldIrql);
    for (Entry = Context->StreamOperationList.Flink; Entry != &Context->StreamOperationList; Entry = Entry->Flink)
    {
        PDXGK_CONTEXT_ORDER_MARKER Marker = CONTAINING_RECORD(Entry, DXGK_CONTEXT_ORDER_MARKER, ContextEntry);

        if (Marker->Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WORK && Marker->Operation->Payload != NULL && InterlockedCompareExchange(&((PVIDSCH_DMA_PACKET)Marker->Operation->Payload)->ContextOrderState, 0, 0) == VIDSCH_CONTEXT_ORDER_SUBMITTED && InterlockedCompareExchange(&((PVIDSCH_DMA_PACKET)Marker->Operation->Payload)->ContextOrderResubmissionPending, 0, 0) != 0)
        {
            Packet = Marker->Operation->Payload;
            break;
        }
    }
    KeReleaseSpinLock(&Context->StreamLock, OldIrql);
    return Packet != NULL && VidSchDispatchContextOrderPacketResubmission(Packet);
}

static VOID NTAPI DxgkpContextOrderWorker(_In_ PVOID Parameter)
{
    PDXGKRNL_CONTEXT Context = Parameter;
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface;
    DXGMMS2_CONTEXT_STREAM_SNAPSHOT_V1 Snapshot;
    DXGMMS2_CONTEXT_ACTION_V1 Action;
    PDXGK_CONTEXT_ORDER_MARKER Marker;
    PDXGK_CONTEXT_ORDER_OPERATION Operation;
    PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture;
    PVIDSCH_DMA_PACKET Packet;
    PDXGKRNL_DEVICE WakeDevice;
    PDXGKRNL_CONTEXT WakeContexts[DXGMMS2_CONTEXT_STREAM_MAX_BROADCAST_CONTEXTS];
    NTSTATUS ActionStatus;
    NTSTATUS Status;
    ULONG WakeContextCount;
    ULONG WakeIndex;

ContinueWorker:
    (VOID)KeWaitForSingleObject(&Context->StreamAdmissionMutex, Executive, KernelMode, FALSE, NULL);
    Status = DxgkpContextOrderCaptureInterface(Context, FALSE, &Interface);
    if (!NT_SUCCESS(Status))
        goto ReleaseWorker;
    for (;;)
    {
        Status = DxgkpContextOrderDrainRetirements(Context, &Interface);
        if (!NT_SUCCESS(Status))
            break;
        if (DxgkpContextOrderCompleteOneWork(Context, &Interface))
            continue;
        if (DxgkpContextOrderResubmitOneWork(Context))
            break;
        RtlZeroMemory(&Snapshot, sizeof(Snapshot));
        Snapshot.Size = DXGMMS2_CONTEXT_STREAM_SNAPSHOT_V1_SIZE;
        Snapshot.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
        Status = Interface.QueryContextStream(Interface.AdapterHandle, Context->Mms2ContextStream, &Snapshot);
        if (!NT_SUCCESS(Status) || Snapshot.LastSubmittedSequence == Snapshot.LastAdmittedSequence)
            break;
        if (!DxgkpContextOrderFindNextMarker(Context, Snapshot.LastSubmittedSequence + 1, &Marker))
            break;
        Operation = Marker->Operation;
        if (Operation->Type != DXGK_CONTEXT_ORDER_TYPE_WORK &&
            Operation->Type != DXGK_CONTEXT_ORDER_TYPE_WAIT &&
            Operation->Type != DXGK_CONTEXT_ORDER_TYPE_SIGNAL &&
            Operation->Type != DXGK_CONTEXT_ORDER_TYPE_COMPLETION)
            break;
        Packet = NULL;
        if (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WORK)
        {
            Packet = Operation->Payload;
            /* A DPC may temporarily own the provider dispatch claim after
             * our earlier peek.  The logical context claim remains valid;
             * retry it without claiming the same action a second time. */
            if (Packet != NULL && InterlockedCompareExchange(&Packet->ContextOrderState, 0, 0) == VIDSCH_CONTEXT_ORDER_CLAIMED)
            {
                VidSchDispatchClaimedContextOrderPacket(Packet);
                break;
            }
            if (Packet == NULL || (!VidSchIsContextOrderPacketDispatchable(Packet) && InterlockedCompareExchange((volatile LONG *)&Packet->ContextOrderAbortStatus, 0, 0) == STATUS_PENDING))
                break;
        }
        RtlZeroMemory(&Action, sizeof(Action));
        Action.Size = DXGMMS2_CONTEXT_ACTION_V1_SIZE;
        Action.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
        Status = Interface.ClaimNextAction(Interface.AdapterHandle, Context->Mms2ContextStream, &Action);
        /* A pending signal has no claim until its preceding work completes. */
        if (Status != STATUS_SUCCESS)
            break;
        if (Action.ClientTag != (ULONGLONG)(ULONG_PTR)Operation || Action.ObjectId != (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WORK ? 0 : (ULONGLONG)(ULONG_PTR)Operation) || Action.Sequence != Marker->Sequence)
        {
            (VOID)Interface.CommitAction(Interface.AdapterHandle, Context->Mms2ContextStream, Action.Sequence, Action.ClaimToken, STATUS_CANCELLED);
            continue;
        }
        if (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WORK)
        {
            if (Action.Type != Dxgmms2ContextActionWork)
            {
                (VOID)Interface.CommitAction(Interface.AdapterHandle, Context->Mms2ContextStream, Action.Sequence, Action.ClaimToken, STATUS_CANCELLED);
                continue;
            }
            Packet->ContextOrderClaimToken = Action.ClaimToken;
            KeMemoryBarrier();
            if (InterlockedCompareExchange(&Packet->ContextOrderState, VIDSCH_CONTEXT_ORDER_CLAIMED, VIDSCH_CONTEXT_ORDER_ADMITTED) != VIDSCH_CONTEXT_ORDER_ADMITTED)
            {
                (VOID)Interface.CommitAction(Interface.AdapterHandle, Context->Mms2ContextStream, Action.Sequence, Action.ClaimToken, STATUS_CANCELLED);
                continue;
            }
            if (InterlockedCompareExchange((volatile LONG *)&Packet->ContextOrderAbortStatus, 0, 0) != STATUS_PENDING)
            {
                DxgkContextOrderAbortPacket(Packet, Packet->ContextOrderAbortStatus);
                break;
            }
            VidSchDispatchClaimedContextOrderPacket(Packet);
            break;
        }
        if (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_COMPLETION)
        {
            if (Action.Type != Dxgmms2ContextActionSignal ||
                Operation->Payload == NULL ||
                Operation->CompletionRoutine == NULL)
            {
                (VOID)Interface.CommitAction(Interface.AdapterHandle,
                                             Context->Mms2ContextStream,
                                             Action.Sequence,
                                             Action.ClaimToken,
                                             STATUS_CANCELLED);
                continue;
            }
            ActionStatus = Operation->CompletionRoutine(Operation->Payload);
            if (ActionStatus == STATUS_PENDING)
                ActionStatus = STATUS_INTERNAL_ERROR;
            Status = Interface.CommitAction(Interface.AdapterHandle,
                                            Context->Mms2ContextStream,
                                            Action.Sequence,
                                            Action.ClaimToken,
                                            ActionStatus);
            if (Status == STATUS_INVALID_HANDLE ||
                Status == STATUS_INVALID_PARAMETER ||
                Status == STATUS_OBJECT_TYPE_MISMATCH)
            {
                break;
            }
            continue;
        }
        Capture = Operation->Payload;
        if (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WAIT)
        {
            if (Action.Type != Dxgmms2ContextActionWait || Capture == NULL)
            {
                (VOID)Interface.CommitAction(Interface.AdapterHandle, Context->Mms2ContextStream, Action.Sequence, Action.ClaimToken, STATUS_CANCELLED);
                continue;
            }
            ActionStatus = DxgkContextSyncExecute(Capture);
            if (ActionStatus == STATUS_ALREADY_COMPLETE)
                ActionStatus = STATUS_SUCCESS;
            Status = Interface.CommitAction(Interface.AdapterHandle, Context->Mms2ContextStream, Action.Sequence, Action.ClaimToken, ActionStatus);
            if (ActionStatus == STATUS_PENDING)
                break;
            if (Status == STATUS_INVALID_HANDLE || Status == STATUS_INVALID_PARAMETER || Status == STATUS_OBJECT_TYPE_MISMATCH)
                break;
            continue;
        }
        if (Action.Type != Dxgmms2ContextActionSignal || Capture == NULL)
        {
            (VOID)Interface.CommitAction(Interface.AdapterHandle, Context->Mms2ContextStream, Action.Sequence, Action.ClaimToken, STATUS_CANCELLED);
            continue;
        }
        WakeDevice = Capture->Device;
        if (WakeDevice != NULL && !DxgkReferenceDevice(WakeDevice))
            WakeDevice = NULL;
        ActionStatus = DxgkContextSyncExecute(Capture);
        if (ActionStatus == STATUS_ALREADY_COMPLETE)
            ActionStatus = STATUS_SUCCESS;
        if (ActionStatus == STATUS_PENDING)
            ActionStatus = STATUS_INTERNAL_ERROR;
        WakeContextCount = 0;
        for (WakeIndex = 0; WakeIndex < Operation->MarkerCount; ++WakeIndex)
        {
            PDXGKRNL_CONTEXT WakeContext = Operation->Markers[WakeIndex].Context;

            ASSERT(WakeContext != NULL);
            if (WakeContext != NULL)
            {
                InterlockedIncrement(&WakeContext->ReferenceCount);
                WakeContexts[WakeContextCount++] = WakeContext;
            }
        }
        (VOID)Interface.CommitAction(Interface.AdapterHandle, Context->Mms2ContextStream, Action.Sequence, Action.ClaimToken, ActionStatus);
        for (WakeIndex = 0; WakeIndex < WakeContextCount; ++WakeIndex)
        {
            DxgkContextOrderScheduleReferenced(WakeContexts[WakeIndex]);
            DxgkDereferenceContext(WakeContexts[WakeIndex]);
        }
        if (WakeDevice != NULL)
        {
            DxgkContextOrderWakeDevice(WakeDevice);
            DxgkDereferenceDevice(WakeDevice);
        }
        continue;
    }

ReleaseWorker:
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    if (InterlockedCompareExchange(&Context->StreamWorkerQueued, 0, 1) == 1)
    {
        KeSetEvent(&Context->StreamDrainedEvent, IO_NO_INCREMENT, FALSE);
        DxgkDereferenceContext(Context);
        return;
    }
    if (InterlockedCompareExchange(&Context->StreamWorkerQueued, 1, 2) == 2)
        goto ContinueWorker;
    ASSERT(FALSE);
    InterlockedExchange(&Context->StreamWorkerQueued, 0);
    KeSetEvent(&Context->StreamDrainedEvent, IO_NO_INCREMENT, FALSE);
    DxgkDereferenceContext(Context);
}

static BOOLEAN
DxgkpContextOrderQueueContext(
    _Inout_ PDXGKRNL_CONTEXT Context)
{
    PVIDSCH_CONTEXT Scheduler;
    KIRQL OldIrql;
    BOOLEAN Queued = FALSE;

    if (Context->Device == NULL || Context->Device->Adapter == NULL)
        return FALSE;
    Scheduler = (PVIDSCH_CONTEXT)Context->Device->Adapter->VidSchContext;
    if (Scheduler == NULL)
        return FALSE;

    KeAcquireSpinLock(&Scheduler->ContextOrderReadyLock, &OldIrql);
    if (InterlockedCompareExchange(&Scheduler->ContextOrderThreadStopping, 0, 0) == 0)
    {
        DPT_SCOPE Trace = DxgPresentTraceContextBegin(
            HandleToUlong(PsGetProcessId(Context->Device->ProcessRecord->Process)));
        Context->TraceReadyStart = Trace.Start;
        Context->TraceReadyEpoch = Trace.Epoch;
        ASSERT(IsListEmpty(&Context->StreamReadyEntry));
        InsertTailList(&Scheduler->ContextOrderReadyList, &Context->StreamReadyEntry);
        Queued = TRUE;
    }
    KeReleaseSpinLock(&Scheduler->ContextOrderReadyLock, OldIrql);

    if (Queued)
        KeSetEvent(&Scheduler->ContextOrderReadyEvent, IO_NO_INCREMENT, FALSE);
    return Queued;
}

static VOID NTAPI
DxgkpContextOrderSchedulerThread(
    _In_ PVOID Parameter)
{
    PVIDSCH_CONTEXT Scheduler = Parameter;

    KeSetPriorityThread(KeGetCurrentThread(), LOW_REALTIME_PRIORITY);
    for (;;)
    {
        BOOLEAN Stop;

        (VOID)KeWaitForSingleObject(&Scheduler->ContextOrderReadyEvent,
                                    Executive,
                                    KernelMode,
                                    FALSE,
                                    NULL);
        for (;;)
        {
            PDXGKRNL_CONTEXT Context = NULL;
            PLIST_ENTRY Entry;
            KIRQL OldIrql;

            KeAcquireSpinLock(&Scheduler->ContextOrderReadyLock, &OldIrql);
            if (!IsListEmpty(&Scheduler->ContextOrderReadyList))
            {
                Entry = RemoveHeadList(&Scheduler->ContextOrderReadyList);
                InitializeListHead(Entry);
                Context = CONTAINING_RECORD(Entry, DXGKRNL_CONTEXT, StreamReadyEntry);
            }
            Stop = Context == NULL &&
                   InterlockedCompareExchange(&Scheduler->ContextOrderThreadStopping, 0, 0) != 0;
            KeReleaseSpinLock(&Scheduler->ContextOrderReadyLock, OldIrql);

            if (Context == NULL)
                break;
            {
                DPT_SCOPE Trace = {0};
                Trace.Start = Context->TraceReadyStart;
                Trace.Epoch = Context->TraceReadyEpoch;
                DxgPresentTraceContextEnd(Trace, Context->NodeOrdinal, 0);
            }
            DxgkpContextOrderWorker(Context);
        }
        if (Stop)
            break;
    }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

NTSTATUS
DxgkContextOrderStartSchedulerWorker(
    _Inout_ PVIDSCH_CONTEXT Scheduler)
{
    HANDLE ThreadHandle;
    PETHREAD Thread;
    NTSTATUS Status;

    PAGED_CODE();
    if (Scheduler == NULL || Scheduler->ContextOrderThread != NULL)
        return STATUS_INVALID_PARAMETER;

    KeInitializeSpinLock(&Scheduler->ContextOrderReadyLock);
    InitializeListHead(&Scheduler->ContextOrderReadyList);
    KeInitializeEvent(&Scheduler->ContextOrderReadyEvent, SynchronizationEvent, FALSE);
    Scheduler->ContextOrderThreadStopping = 0;

    Status = PsCreateSystemThread(&ThreadHandle,
                                  THREAD_ALL_ACCESS,
                                  NULL,
                                  NULL,
                                  NULL,
                                  DxgkpContextOrderSchedulerThread,
                                  Scheduler);
    if (!NT_SUCCESS(Status))
        return Status;

    Status = ObReferenceObjectByHandle(ThreadHandle,
                                       THREAD_ALL_ACCESS,
                                       *PsThreadType,
                                       KernelMode,
                                       (PVOID *)&Thread,
                                       NULL);
    if (!NT_SUCCESS(Status))
    {
        InterlockedExchange(&Scheduler->ContextOrderThreadStopping, 1);
        KeSetEvent(&Scheduler->ContextOrderReadyEvent, IO_NO_INCREMENT, FALSE);
        (VOID)ZwWaitForSingleObject(ThreadHandle, FALSE, NULL);
        ZwClose(ThreadHandle);
        return Status;
    }
    ZwClose(ThreadHandle);
    Scheduler->ContextOrderThread = Thread;
    return STATUS_SUCCESS;
}

VOID
DxgkContextOrderStopSchedulerWorker(
    _Inout_ PVIDSCH_CONTEXT Scheduler)
{
    PETHREAD Thread;
    KIRQL OldIrql;

    PAGED_CODE();
    if (Scheduler == NULL || Scheduler->ContextOrderThread == NULL)
        return;

    KeAcquireSpinLock(&Scheduler->ContextOrderReadyLock, &OldIrql);
    InterlockedExchange(&Scheduler->ContextOrderThreadStopping, 1);
    Thread = Scheduler->ContextOrderThread;
    KeReleaseSpinLock(&Scheduler->ContextOrderReadyLock, OldIrql);
    KeSetEvent(&Scheduler->ContextOrderReadyEvent, IO_NO_INCREMENT, FALSE);

    (VOID)KeWaitForSingleObject(Thread, Executive, KernelMode, FALSE, NULL);
    ObDereferenceObject(Thread);
    Scheduler->ContextOrderThread = NULL;
    ASSERT(IsListEmpty(&Scheduler->ContextOrderReadyList));
}

static VOID DxgkpContextOrderSortContexts(_Out_writes_(ContextCount) PDXGKRNL_CONTEXT *SortedContexts, _In_reads_(ContextCount) PDXGKRNL_CONTEXT const *Contexts, _In_ ULONG ContextCount)
{
    ULONG ContextIndex;

    for (ContextIndex = 0; ContextIndex < ContextCount; ++ContextIndex)
    {
        ULONG InsertIndex = ContextIndex;

        while (InsertIndex != 0 && (ULONG_PTR)SortedContexts[InsertIndex - 1] > (ULONG_PTR)Contexts[ContextIndex])
        {
            SortedContexts[InsertIndex] = SortedContexts[InsertIndex - 1];
            --InsertIndex;
        }
        SortedContexts[InsertIndex] = Contexts[ContextIndex];
    }
}

/* A full stream holds a wait or a signal back until it drains, like a submission. */
static NTSTATUS
DxgkpContextOrderHoldUntilRoom(
    _Inout_ PDXGKRNL_CONTEXT Context)
{
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Context != NULL);
    ASSERT(Context->Device != NULL);
    ASSERT(Context->Device->Adapter == NULL || Context->Device->Adapter->KmdTransactionOwnerThread != PsGetCurrentThread());
    do
    {
        Status = DxgkContextOrderWaitForRoom(Context, DxgkContextOrderRoomSync, KeQueryInterruptTime() + (ULONGLONG)VIDSCH_CONTEXT_BACKPRESSURE_MS * 10000ULL);
        if (Status != STATUS_DEVICE_BUSY)
            return Status;
        Status = VidSchPolicySubmitRoomStatus(InterlockedCompareExchange(&Context->Device->ExecutionState, 0, 0) == D3DKMT_DEVICEEXECUTION_ACTIVE,
                                              InterlockedCompareExchange(&Context->Destroying, 0, 0) != 0,
                                              PsIsThreadTerminating(PsGetCurrentThread()));
    } while (Status == STATUS_PENDING);
    return Status;
}

NTSTATUS DxgkContextOrderAdmitWait(_Inout_ PDXGKRNL_CONTEXT Context, _In_ DXGK_CONTEXT_SYNC_OPERATION SyncOperation, _In_reads_(ObjectCount) const D3DKMT_HANDLE *ObjectHandles, _In_ ULONG ObjectCount, _In_ UINT64 FenceValue, _In_reads_opt_(ObjectCount) CONST UINT64 *FenceValueArray, _In_ KPROCESSOR_MODE AccessMode)
{
    PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture;
    PDXGK_CONTEXT_ORDER_OPERATION Operation;
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface;
    DXGMMS2_ADMIT_CONTEXT_WAIT_V1 Info;
    ULONGLONG Sequence = 0;
    BOOLEAN QueuedStateClaimed = FALSE;
    NTSTATUS Status;

    PAGED_CODE();
    if (Context == NULL || Context->Device == NULL)
        return STATUS_INVALID_PARAMETER;
    Capture = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Capture), DXGK_CONTEXT_ORDER_OPERATION_TAG);
    if (Capture == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = DxgkContextSyncCapture(Context->Device, Context->Device->OwnerProcess, AccessMode, SyncOperation, ObjectHandles, ObjectCount, 0, FenceValue, FenceValueArray, Capture);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Capture, DXGK_CONTEXT_ORDER_OPERATION_TAG);
        return Status;
    }
    Operation = DxgkpContextOrderAllocateOperation(DXGK_CONTEXT_ORDER_TYPE_WAIT, 1, Capture, NULL, DxgkpContextOrderReleaseSync);
    if (Operation == NULL)
    {
        DxgkContextSyncRelease(Capture);
        ExFreePoolWithTag(Capture, DXGK_CONTEXT_ORDER_OPERATION_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    (VOID)KeWaitForSingleObject(&Context->StreamAdmissionMutex, Executive, KernelMode, FALSE, NULL);
    if (InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0 || !DxgkReferenceContext(Context))
    {
        Status = STATUS_DELETE_PENDING;
        goto Failure;
    }
    Operation->Markers[0].Context = Context;
    Status = DxgkpContextOrderCaptureInterface(Context, TRUE, &Interface);
    if (!NT_SUCCESS(Status))
        goto Failure;
    if (Interface.AdmitWait == NULL || Interface.ResolveWait == NULL)
    {
        Status = STATUS_REVISION_MISMATCH;
        goto Failure;
    }
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = DXGMMS2_ADMIT_CONTEXT_WAIT_V1_SIZE;
    Info.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    Info.ObjectId = (ULONGLONG)(ULONG_PTR)Operation;
    Info.FenceValue = FenceValue;
    Info.ClientTag = (ULONGLONG)(ULONG_PTR)Operation;
    Status = DxgkContextSyncAdmitWaitState(Capture);
    if (!NT_SUCCESS(Status))
    {
        KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
        DxgkpContextOrderFreeUnpublishedOperation(Operation);
        return Status;
    }
    QueuedStateClaimed = TRUE;
    DxgkDeviceWorkCoreInitializeIdleItem(&Operation->IdleItem, &Context->Device->WorkLedger);
    /* A device that is already stopped has nobody left to wait for its idle state. */
    (VOID)DxgkDeviceWorkCoreActivate(&Operation->IdleItem);

RetryAdmission:
    Status = DxgkpContextOrderQueryRoom(Context, &Interface, DxgkContextOrderRoomSync);
    if (NT_SUCCESS(Status))
        Status = Interface.AdmitWait(Interface.AdapterHandle, Context->Mms2ContextStream, &Info, &Sequence);
    if (Status == STATUS_DEVICE_BUSY)
    {
        if (Context->Device != NULL &&
            Context->Device->Adapter != NULL &&
            Context->Device->Adapter->KmdTransactionOwnerThread ==
                PsGetCurrentThread())
        {
            Status = STATUS_RETRY;
            goto Failure;
        }

        KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
        Status = DxgkpContextOrderHoldUntilRoom(Context);
        (VOID)KeWaitForSingleObject(&Context->StreamAdmissionMutex,
                                    Executive,
                                    KernelMode,
                                    FALSE,
                                    NULL);
        if (InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0)
        {
            Status = STATUS_DELETE_PENDING;
            goto Failure;
        }
        if (!NT_SUCCESS(Status))
            goto Failure;
        Status = DxgkpContextOrderCaptureInterface(Context, TRUE, &Interface);
        if (!NT_SUCCESS(Status))
            goto Failure;
        if (Interface.AdmitWait == NULL || Interface.ResolveWait == NULL)
        {
            Status = STATUS_REVISION_MISMATCH;
            goto Failure;
        }
        goto RetryAdmission;
    }
    if (!NT_SUCCESS(Status))
        goto Failure;
    DxgkpContextOrderPublishMarker(Operation, 0, Context, Sequence);
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    DxgkContextOrderScheduleReferenced(Context);
    return STATUS_SUCCESS;

Failure:
    DxgkDeviceWorkCoreComplete(&Operation->IdleItem);
    if (QueuedStateClaimed)
        DxgkContextSyncCancelWaitState(Capture);
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    DxgkpContextOrderFreeUnpublishedOperation(Operation);
    return Status;
}

static NTSTATUS DxgkpContextOrderAdmitSignalOnce(_In_reads_(ContextCount) PDXGKRNL_CONTEXT const *Contexts, _In_ ULONG ContextCount, _In_ DXGK_CONTEXT_SYNC_OPERATION SyncOperation, _In_reads_opt_(ObjectCount) const D3DKMT_HANDLE *ObjectHandles, _In_ ULONG ObjectCount, _In_ ULONG SignalFlags, _In_ UINT64 PayloadValue, _In_reads_opt_(ObjectCount) CONST UINT64 *PayloadValueArray, _In_ KPROCESSOR_MODE AccessMode)
{
    PDXGKRNL_CONTEXT SortedContexts[DXGMMS2_CONTEXT_STREAM_MAX_BROADCAST_CONTEXTS];
    DXGMMS2_CONTEXT_STREAM_HANDLE StreamHandles[DXGMMS2_CONTEXT_STREAM_MAX_BROADCAST_CONTEXTS];
    ULONGLONG Sequences[DXGMMS2_CONTEXT_STREAM_MAX_BROADCAST_CONTEXTS];
    PDXGKRNL_CONTEXT_SYNC_CAPTURE Capture;
    PDXGK_CONTEXT_ORDER_OPERATION Operation;
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface;
    DXGMMS2_ADMIT_CONTEXT_SIGNAL_V1 Info;
    PDXGKRNL_DEVICE Device;
    ULONGLONG TransactionId = 0;
    ULONG LockedCount = 0;
    ULONG ReferencedCount = 0;
    ULONG ContextIndex;
    ULONG CompareIndex;
    NTSTATUS Status;

    PAGED_CODE();
    if (Contexts == NULL || ContextCount == 0 || ContextCount > DXGMMS2_CONTEXT_STREAM_MAX_BROADCAST_CONTEXTS || Contexts[0] == NULL || Contexts[0]->Device == NULL)
        return STATUS_INVALID_PARAMETER;
    Device = Contexts[0]->Device;
    for (ContextIndex = 0; ContextIndex < ContextCount; ++ContextIndex)
    {
        if (Contexts[ContextIndex] == NULL || Contexts[ContextIndex]->Device != Device)
            return STATUS_INVALID_HANDLE;
        for (CompareIndex = 0; CompareIndex < ContextIndex; ++CompareIndex)
        {
            if (Contexts[CompareIndex] == Contexts[ContextIndex])
                return STATUS_INVALID_PARAMETER;
        }
    }
    Capture = ExAllocatePoolWithTag(NonPagedPool, sizeof(*Capture), DXGK_CONTEXT_ORDER_OPERATION_TAG);
    if (Capture == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Status = DxgkContextSyncCapture(Device, Device->OwnerProcess, AccessMode, SyncOperation, ObjectHandles, ObjectCount, SignalFlags, PayloadValue, PayloadValueArray, Capture);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Capture, DXGK_CONTEXT_ORDER_OPERATION_TAG);
        return Status;
    }
    Operation = DxgkpContextOrderAllocateOperation(DXGK_CONTEXT_ORDER_TYPE_SIGNAL, ContextCount, Capture, NULL, DxgkpContextOrderReleaseSync);
    if (Operation == NULL)
    {
        DxgkContextSyncRelease(Capture);
        ExFreePoolWithTag(Capture, DXGK_CONTEXT_ORDER_OPERATION_TAG);
        return STATUS_INSUFFICIENT_RESOURCES;
    }
    DxgkpContextOrderSortContexts(SortedContexts, Contexts, ContextCount);
    for (LockedCount = 0; LockedCount < ContextCount; ++LockedCount)
        (VOID)KeWaitForSingleObject(&SortedContexts[LockedCount]->StreamAdmissionMutex, Executive, KernelMode, FALSE, NULL);
    for (ContextIndex = 0; ContextIndex < ContextCount; ++ContextIndex)
    {
        if (InterlockedCompareExchange(&Contexts[ContextIndex]->StreamStopping, 0, 0) != 0 || !DxgkReferenceContext(Contexts[ContextIndex]))
        {
            Status = STATUS_DELETE_PENDING;
            goto Failure;
        }
        Operation->Markers[ContextIndex].Context = Contexts[ContextIndex];
        ReferencedCount++;
        StreamHandles[ContextIndex] = Contexts[ContextIndex]->Mms2ContextStream;
        Sequences[ContextIndex] = 0;
    }
    Status = DxgkContextSyncAdmitFenceValues(Capture);
    if (!NT_SUCCESS(Status))
    {
        /* The failure of a device raises its fences to their last value; a signal behind it has nothing left to do. */
        if (InterlockedCompareExchange(&Device->ExecutionState, 0, 0) != D3DKMT_DEVICEEXECUTION_ACTIVE &&
            DxgkDeviceMemoryAvailable(Device))
        {
            Status = STATUS_SUCCESS;
        }
        goto Failure;
    }
    /* A signal directly behind unretired work of its contexts does not need
     * a stream entry. Queued there, it would hold every later packet of each
     * context until all of that work retired, one GPU job in flight at a time. */
    if ((SignalFlags & DXGK_CONTEXT_SYNC_SIGNAL_AT_SUBMISSION) == 0 &&
        DxgkpContextOrderAttachRetireSignal(SortedContexts, ContextCount, Capture))
    {
        Operation->Payload = NULL;
        while (LockedCount != 0)
            KeReleaseMutex(&SortedContexts[--LockedCount]->StreamAdmissionMutex, FALSE);
        /* The work may already be complete and only awaiting its drain. */
        for (ContextIndex = 0; ContextIndex < ContextCount; ++ContextIndex)
            DxgkContextOrderScheduleReferenced(Contexts[ContextIndex]);
        DxgkpContextOrderFreeUnpublishedOperation(Operation);
        return STATUS_SUCCESS;
    }
    Status = DxgkpContextOrderCaptureInterface(Contexts[0], TRUE, &Interface);
    if (!NT_SUCCESS(Status))
        goto Failure;
    if (Interface.AdmitSignal == NULL)
    {
        Status = STATUS_REVISION_MISMATCH;
        goto Failure;
    }
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = DXGMMS2_ADMIT_CONTEXT_SIGNAL_V1_SIZE;
    Info.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    Info.Flags = (SignalFlags & DXGK_CONTEXT_SYNC_SIGNAL_AT_SUBMISSION) != 0 ? DXGMMS2_CONTEXT_SIGNAL_AT_SUBMISSION : 0;
    Info.ContextCount = ContextCount;
    Info.ContextHandles = StreamHandles;
    Info.Sequences = Sequences;
    Info.ObjectId = (ULONGLONG)(ULONG_PTR)Operation;
    Info.FenceValue = PayloadValue;
    Info.ClientTag = (ULONGLONG)(ULONG_PTR)Operation;
    for (ContextIndex = 0; ContextIndex < ContextCount; ++ContextIndex)
    {
        Status = DxgkpContextOrderQueryRoom(Contexts[ContextIndex], &Interface, DxgkContextOrderRoomSync);
        if (!NT_SUCCESS(Status))
            goto Failure;
    }
    Status = Interface.AdmitSignal(Interface.AdapterHandle, &Info, &TransactionId);
    if (!NT_SUCCESS(Status))
        goto Failure;
    ASSERT(TransactionId != 0);
    DxgkContextSyncAdmitSignalState(Capture);
    for (ContextIndex = 0; ContextIndex < ContextCount; ++ContextIndex)
        DxgkpContextOrderPublishMarker(Operation, ContextIndex, Contexts[ContextIndex], Sequences[ContextIndex]);
    while (LockedCount != 0)
        KeReleaseMutex(&SortedContexts[--LockedCount]->StreamAdmissionMutex, FALSE);
    for (ContextIndex = 0; ContextIndex < ContextCount; ++ContextIndex)
        DxgkContextOrderScheduleReferenced(Contexts[ContextIndex]);
    return STATUS_SUCCESS;

Failure:
    while (LockedCount != 0)
        KeReleaseMutex(&SortedContexts[--LockedCount]->StreamAdmissionMutex, FALSE);
    ASSERT(ReferencedCount <= ContextCount);
    DxgkpContextOrderFreeUnpublishedOperation(Operation);
    return Status;
}

NTSTATUS DxgkContextOrderAdmitSignal(_In_reads_(ContextCount) PDXGKRNL_CONTEXT const *Contexts, _In_ ULONG ContextCount, _In_ DXGK_CONTEXT_SYNC_OPERATION SyncOperation, _In_reads_opt_(ObjectCount) const D3DKMT_HANDLE *ObjectHandles, _In_ ULONG ObjectCount, _In_ ULONG SignalFlags, _In_ UINT64 PayloadValue, _In_reads_opt_(ObjectCount) CONST UINT64 *PayloadValueArray, _In_ KPROCESSOR_MODE AccessMode)
{
    ULONG Index;
    NTSTATUS Status;

    PAGED_CODE();
    for (;;)
    {
        Status = DxgkpContextOrderAdmitSignalOnce(Contexts, ContextCount, SyncOperation, ObjectHandles, ObjectCount,
                                                  SignalFlags, PayloadValue, PayloadValueArray, AccessMode);
        if (Status != STATUS_DEVICE_BUSY)
            return Status;
        /* A failed admission publishes nothing; wait for room with no lock held, as wait and work admission do. */
        if (Contexts[0]->Device->Adapter != NULL &&
            Contexts[0]->Device->Adapter->KmdTransactionOwnerThread == PsGetCurrentThread())
            return Status;
        for (Index = 0; Index < ContextCount; ++Index)
        {
            Status = DxgkpContextOrderHoldUntilRoom(Contexts[Index]);
            if (!NT_SUCCESS(Status))
                return Status;
        }
    }
}

NTSTATUS
DxgkContextOrderAdmitCompletion(
    _Inout_ PDXGKRNL_CONTEXT Context,
    _Inout_ PVOID CallbackContext,
    _In_ PDXGK_CONTEXT_ORDER_COMPLETION_ROUTINE CompletionRoutine,
    _In_ PDXGK_CONTEXT_ORDER_COMPLETION_RELEASE_ROUTINE ReleaseRoutine)
{
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface;
    DXGMMS2_CONTEXT_STREAM_HANDLE StreamHandle;
    DXGMMS2_ADMIT_CONTEXT_SIGNAL_V1 Info;
    PDXGK_CONTEXT_ORDER_OPERATION Operation;
    ULONGLONG Sequence = 0;
    ULONGLONG TransactionId = 0;
    NTSTATUS Status;

    PAGED_CODE();
    if (Context == NULL || Context->Device == NULL || CallbackContext == NULL ||
        CompletionRoutine == NULL || ReleaseRoutine == NULL)
    {
        return STATUS_INVALID_PARAMETER;
    }

    Operation = DxgkpContextOrderAllocateOperation(
                    DXGK_CONTEXT_ORDER_TYPE_COMPLETION,
                    1,
                    CallbackContext,
                    NULL,
                    DxgkpContextOrderReleaseCompletion);
    if (Operation == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Operation->CompletionRoutine = CompletionRoutine;
    Operation->CompletionReleaseRoutine = ReleaseRoutine;

    (VOID)KeWaitForSingleObject(&Context->StreamAdmissionMutex,
                                Executive,
                                KernelMode,
                                FALSE,
                                NULL);
    if (InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0 ||
        !DxgkReferenceContext(Context))
    {
        Status = STATUS_DELETE_PENDING;
        goto Failure;
    }
    Operation->Markers[0].Context = Context;
    Status = DxgkpContextOrderCaptureInterface(Context, TRUE, &Interface);
    if (!NT_SUCCESS(Status))
        goto Failure;
    if (Interface.AdmitSignal == NULL)
    {
        Status = STATUS_REVISION_MISMATCH;
        goto Failure;
    }

    StreamHandle = Context->Mms2ContextStream;
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = DXGMMS2_ADMIT_CONTEXT_SIGNAL_V1_SIZE;
    Info.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    Info.ContextCount = 1;
    Info.ContextHandles = &StreamHandle;
    Info.Sequences = &Sequence;
    Info.ObjectId = (ULONGLONG)(ULONG_PTR)Operation;
    Info.ClientTag = (ULONGLONG)(ULONG_PTR)Operation;
    /* An ordinary signal becomes claimable only after prior work retires. */
    Status = Interface.AdmitSignal(Interface.AdapterHandle,
                                   &Info,
                                   &TransactionId);
    if (!NT_SUCCESS(Status))
        goto Failure;
    ASSERT(TransactionId != 0 && Sequence != 0);
    DxgkpContextOrderPublishMarker(Operation, 0, Context, Sequence);
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    DxgkContextOrderScheduleReferenced(Context);
    return STATUS_SUCCESS;

Failure:
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    Operation->Payload = NULL;
    Operation->CompletionReleaseRoutine = NULL;
    DxgkpContextOrderFreeUnpublishedOperation(Operation);
    return Status;
}

VOID DxgkContextOrderScheduleReferenced(_Inout_ PDXGKRNL_CONTEXT Context)
{
    LONG State;

    if (Context == NULL || Context->Mms2ContextStream == NULL)
        return;
    InterlockedIncrement(&Context->ReferenceCount);
    for (;;)
    {
        State = InterlockedCompareExchange(&Context->StreamWorkerQueued, 0, 0);
        if (State == 0)
        {
            if (InterlockedCompareExchange(&Context->StreamWorkerQueued, 1, 0) != 0)
                continue;
            KeClearEvent(&Context->StreamDrainedEvent);
            if (!DxgkpContextOrderQueueContext(Context))
            {
                InterlockedExchange(&Context->StreamWorkerQueued, 0);
                KeSetEvent(&Context->StreamDrainedEvent, IO_NO_INCREMENT, FALSE);
                DxgkDereferenceContext(Context);
            }
            return;
        }
        if (State == 1)
        {
            if (InterlockedCompareExchange(&Context->StreamWorkerQueued, 2, 1) != 1)
                continue;
            break;
        }
        if (State == 2)
            break;
        ASSERT(FALSE);
        break;
    }
    DxgkDereferenceContext(Context);
}

static NTSTATUS
DxgkpContextOrderWaitForRoomMeasured(
    _Inout_ PDXGKRNL_CONTEXT Context,
    _In_ DXGK_CONTEXT_ORDER_ROOM Room,
    _In_ ULONGLONG Deadline)
{
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface;
    LARGE_INTEGER Timeout;
    ULONGLONG Now;
    NTSTATUS Status;
    BOOLEAN AdmissionLocked = FALSE;
    BOOLEAN RundownHeld = FALSE;

    PAGED_CODE();
    if (Context == NULL || Deadline == 0)
        return STATUS_INVALID_PARAMETER;
    if (!ExAcquireRundownProtection(&Context->StreamAdmissionRundown))
        return STATUS_DELETE_PENDING;
    RundownHeld = TRUE;
    (VOID)KeWaitForSingleObject(&Context->StreamAdmissionMutex,
                                Executive,
                                KernelMode,
                                FALSE,
                                NULL);
    AdmissionLocked = TRUE;
    if (InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0)
    {
        Status = STATUS_DELETE_PENDING;
        goto Cleanup;
    }
    Status = DxgkpContextOrderCaptureInterface(Context, TRUE, &Interface);
    if (!NT_SUCCESS(Status))
        goto Cleanup;
    Status = DxgkpContextOrderDrainRetirements(Context, &Interface);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    Status = DxgkpContextOrderQueryRoom(Context, &Interface, Room);
    if (Status != STATUS_DEVICE_BUSY)
        goto Cleanup;

    Now = KeQueryInterruptTime();
    if (Now >= Deadline)
    {
        Status = STATUS_DEVICE_BUSY;
        goto Cleanup;
    }
    KeClearEvent(&Context->StreamRoomEvent);
    DxgkContextOrderScheduleReferenced(Context);
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    AdmissionLocked = FALSE;

    Timeout.QuadPart = -(LONGLONG)(Deadline - Now);
    Status = KeWaitForSingleObject(&Context->StreamRoomEvent,
                                   Executive,
                                   KernelMode,
                                   FALSE,
                                   &Timeout);
    if (Status == STATUS_TIMEOUT)
        Status = STATUS_DEVICE_BUSY;

Cleanup:
    if (AdmissionLocked)
        KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    if (RundownHeld)
        ExReleaseRundownProtection(&Context->StreamAdmissionRundown);
    return Status;
}

NTSTATUS
DxgkContextOrderCheckRoom(
    _Inout_ PDXGKRNL_CONTEXT Context,
    _In_ DXGK_CONTEXT_ORDER_ROOM Room)
{
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface;
    LARGE_INTEGER NoWait;
    NTSTATUS Status;

    PAGED_CODE();
    if (Context == NULL)
        return STATUS_INVALID_PARAMETER;
    if (!ExAcquireRundownProtection(&Context->StreamAdmissionRundown))
        return STATUS_DELETE_PENDING;
    /* This capacity hint is also called with the KMD transaction held.
     * Retirement may need that transaction while holding the stream mutex. */
    NoWait.QuadPart = 0;
    Status = KeWaitForSingleObject(&Context->StreamAdmissionMutex,
                                    Executive, KernelMode, FALSE, &NoWait);
    if (Status == STATUS_TIMEOUT || !NT_SUCCESS(Status))
    {
        ExReleaseRundownProtection(&Context->StreamAdmissionRundown);
        return Status == STATUS_TIMEOUT ? STATUS_DEVICE_BUSY : Status;
    }
    if (InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0)
    {
        Status = STATUS_DELETE_PENDING;
        goto Cleanup;
    }
    Status = DxgkpContextOrderCaptureInterface(Context, TRUE, &Interface);
    if (!NT_SUCCESS(Status))
        goto Cleanup;

    /* This is only a capacity hint, not an admission reservation. Do not
     * drain retirements here: the caller may hold the miniport transaction.
     * The wait path drains them after yielding that transaction. */
    Status = DxgkpContextOrderQueryRoom(Context, &Interface, Room);

Cleanup:
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    ExReleaseRundownProtection(&Context->StreamAdmissionRundown);
    return Status;
}

NTSTATUS
DxgkContextOrderWaitForRoom(
    _Inout_ PDXGKRNL_CONTEXT Context,
    _In_ DXGK_CONTEXT_ORDER_ROOM Room,
    _In_ ULONGLONG Deadline)
{
    DPT_SCOPE Trace = DxgPresentTraceProducerBegin(Context, DxgTraceContextRoom);
    NTSTATUS Status = DxgkpContextOrderWaitForRoomMeasured(Context, Room, Deadline);
    DxgPresentTraceProducerEnd(Trace, Status);
    return Status;
}

/* Yields the KMD transaction until a refused submission is worth another attempt. */
NTSTATUS
DxgkContextOrderHoldSubmission(
    _In_ PDXGKRNL_ADAPTER Adapter,
    _Inout_ PDXGKRNL_CONTEXT Context,
    _In_ NTSTATUS SubmitStatus,
    _Inout_ PBOOLEAN TransactionHeld)
{
    LARGE_INTEGER Slice;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(SubmitStatus == STATUS_RETRY || SubmitStatus == STATUS_DEVICE_BUSY);
    ASSERT(*TransactionHeld);
    if (SubmitStatus == STATUS_RETRY)
    {
        Status = DxgkYieldKmdTransactionForContextRoom(Adapter, Context, DxgkContextOrderRoomWork,
                                                       KeQueryInterruptTime() + (ULONGLONG)VIDSCH_CONTEXT_BACKPRESSURE_MS * 10000ULL,
                                                       TransactionHeld);
        if (!NT_SUCCESS(Status) && Status != STATUS_DEVICE_BUSY)
            return Status;
    }
    else
    {
        DxgkContextOrderKickContext(Context);
        DxgkEndKmdTransaction(Adapter);
        *TransactionHeld = FALSE;
        Slice.QuadPart = -(LONGLONG)VIDSCH_CONTEXT_BACKPRESSURE_MS * 10000LL;
        (VOID)KeWaitForSingleObject(&Adapter->FenceProgressEvent, Executive, KernelMode, FALSE, &Slice);
        KeClearEvent(&Adapter->FenceProgressEvent);
    }
    Status = VidSchPolicySubmitRoomStatus(InterlockedCompareExchange(&Context->Device->ExecutionState, 0, 0) == D3DKMT_DEVICEEXECUTION_ACTIVE,
                                          InterlockedCompareExchange(&Context->Destroying, 0, 0) != 0,
                                          PsIsThreadTerminating(PsGetCurrentThread()));
    if (Status != STATUS_PENDING)
        return Status;
    if (!*TransactionHeld)
    {
        if (!DxgkBeginKmdTransactionPastMonitorPower(Adapter))
            return STATUS_DELETE_PENDING;
        *TransactionHeld = TRUE;
    }
    return STATUS_SUCCESS;
}

NTSTATUS DxgkContextOrderAdmitPacket(_Inout_ PDXGKRNL_CONTEXT Context, _Inout_ PVIDSCH_DMA_PACKET Packet, _In_ DXGK_CONTEXT_ORDER_ROOM Room)
{
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface;
    DXGMMS2_ADMIT_CONTEXT_WORK_V1 Info;
    PDXGK_CONTEXT_ORDER_OPERATION Operation;
    ULONGLONG Deadline = 0;
    ULONGLONG Sequence = 0;
    NTSTATUS Status;

    PAGED_CODE();
    if (Context == NULL || Packet == NULL || Packet->Context != Context || Packet->ContextOrderOperation != NULL)
        return STATUS_INVALID_PARAMETER;
    Operation = DxgkpContextOrderAllocateOperation(DXGK_CONTEXT_ORDER_TYPE_WORK, 1, Packet, DxgkpContextOrderWorkRetired, DxgkpContextOrderReleaseWork);
    if (Operation == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Operation->FixedFence = !Context->VirtualAddressing;
    VidSchReferenceContextOrderPacket(Packet);
    {
        LARGE_INTEGER NoWait = {{0}};
        BOOLEAN TransactionHeld = Context->Device != NULL &&
            Context->Device->Adapter != NULL &&
            Context->Device->Adapter->KmdTransactionOwnerThread == PsGetCurrentThread();

        /* Retirement owns this mutex and can release the last monitored
         * fence reference, which needs a KMD transaction to unmap its GPU
         * page. Never wait here while owning that transaction: let the
         * submit caller release it and use its existing bounded retry path. */
        Status = KeWaitForSingleObject(&Context->StreamAdmissionMutex,
                                        Executive, KernelMode, FALSE,
                                        TransactionHeld ? &NoWait : NULL);
        if (Status == STATUS_TIMEOUT || !NT_SUCCESS(Status))
        {
            DxgkpContextOrderFreeUnpublishedOperation(Operation);
            return Status == STATUS_TIMEOUT ? STATUS_RETRY : Status;
        }
    }
    if (InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0 || !DxgkReferenceContext(Context))
    {
        Status = STATUS_DELETE_PENDING;
        goto Failure;
    }
    Operation->Markers[0].Context = Context;
    Status = DxgkpContextOrderCaptureInterface(Context, TRUE, &Interface);
    if (!NT_SUCCESS(Status))
        goto Failure;
    if (Interface.AdmitWork == NULL)
    {
        Status = STATUS_REVISION_MISMATCH;
        goto Failure;
    }
    RtlZeroMemory(&Info, sizeof(Info));
    Info.Size = DXGMMS2_ADMIT_CONTEXT_WORK_V1_SIZE;
    Info.Version = DXGMMS2_CONTEXT_STREAM_VERSION_1;
    Info.ClientTag = (ULONGLONG)(ULONG_PTR)Operation;

RetryAdmission:
    Status = DxgkpContextOrderQueryRoom(Context, &Interface, Room);
    if (NT_SUCCESS(Status))
        Status = Interface.AdmitWork(Interface.AdapterHandle, Context->Mms2ContextStream, &Info, &Sequence);
    if (Status == STATUS_DEVICE_BUSY)
    {
        /* LifecycleMutex is held here: retirement can submit, so the yielded wait drains instead. */
        if (Context->Device != NULL &&
            Context->Device->Adapter != NULL &&
            Context->Device->Adapter->KmdTransactionOwnerThread ==
                PsGetCurrentThread())
        {
            Status = STATUS_RETRY;
            goto Failure;
        }
        if (Deadline == 0)
        {
            Deadline = KeQueryInterruptTime() +
                       (ULONGLONG)VIDSCH_CONTEXT_BACKPRESSURE_MS *
                           10000ULL;
        }

        Status = DxgkpContextOrderDrainRetirements(Context, &Interface);
        if (!NT_SUCCESS(Status))
            goto Failure;

        Status = DxgkpContextOrderQueryRoom(Context, &Interface, Room);
        if (NT_SUCCESS(Status))
            Status = Interface.AdmitWork(Interface.AdapterHandle,
                                         Context->Mms2ContextStream,
                                         &Info,
                                         &Sequence);
        if (Status != STATUS_DEVICE_BUSY)
            goto AdmissionComplete;
        if (KeQueryInterruptTime() >= Deadline)
            goto Failure;

        KeClearEvent(&Context->StreamRoomEvent);
        KeMemoryBarrier();
        if (InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0 ||
            Context->Device == NULL ||
            Context->Device->Adapter == NULL ||
            InterlockedCompareExchange(&Context->Device->Adapter->VidSchStopping,
                                       0,
                                       0) != 0)
        {
            Status = STATUS_DELETE_PENDING;
            goto Failure;
        }

        DxgkContextOrderScheduleReferenced(Context);
        KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
        {
            LARGE_INTEGER Timeout;
            ULONGLONG Now = KeQueryInterruptTime();

            Timeout.QuadPart =
                -(LONGLONG)(Deadline > Now ? Deadline - Now : 1);
            Status = KeWaitForSingleObject(&Context->StreamRoomEvent,
                                           Executive,
                                           KernelMode,
                                           FALSE,
                                           &Timeout);
        }
        (VOID)KeWaitForSingleObject(&Context->StreamAdmissionMutex,
                                    Executive,
                                    KernelMode,
                                    FALSE,
                                    NULL);
        if (InterlockedCompareExchange(&Context->StreamStopping, 0, 0) != 0 ||
            Context->Device == NULL ||
            Context->Device->Adapter == NULL ||
            InterlockedCompareExchange(&Context->Device->Adapter->VidSchStopping,
                                       0,
                                       0) != 0)
        {
            Status = STATUS_DELETE_PENDING;
            goto Failure;
        }
        if (Status == STATUS_TIMEOUT)
        {
            Status = STATUS_DEVICE_BUSY;
            goto Failure;
        }
        if (!NT_SUCCESS(Status))
            goto Failure;
        Status = DxgkpContextOrderCaptureInterface(Context, TRUE, &Interface);
        if (!NT_SUCCESS(Status))
            goto Failure;
        goto RetryAdmission;
    }

AdmissionComplete:
    if (!NT_SUCCESS(Status))
        goto Failure;
    DxgkpContextOrderPublishMarker(Operation, 0, Context, Sequence);
    Packet->ContextOrderSequence = Sequence;
    Packet->ContextOrderClaimToken = 0;
    Packet->ContextOrderCompletionStatus = STATUS_PENDING;
    Packet->ContextOrderCompletionPending = 0;
    Packet->ContextOrderResubmissionPending = 0;
    Packet->ContextOrderAbortStatus = STATUS_PENDING;
    Packet->ContextOrderOperation = Operation;
    InterlockedExchange(&Packet->ContextOrderState, VIDSCH_CONTEXT_ORDER_ADMITTED);
    /*
     * The mutex serializes AdmitWork against the marker publish above, and
     * nothing after this point needs it.  It used to be handed to
     * DxgkContextOrderPublishAdmittedPacket, which released it once the
     * caller had published the packet; lock-free admission replaced that call
     * with DxgkContextOrderKickContext, which does not touch the mutex, so
     * every successful admission returned still owning it.  Owning a KMUTEX
     * holds KernelApcDisable below zero at PASSIVE_LEVEL, so the thread
     * reached the amd64 system-service exit with kernel APCs disabled and
     * bugchecked APC_INDEX_MISMATCH against the user return address -- which
     * named gdi32 rather than this function.
     */
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    return STATUS_SUCCESS;

Failure:
    KeReleaseMutex(&Context->StreamAdmissionMutex, FALSE);
    DxgkpContextOrderFreeUnpublishedOperation(Operation);
    return Status;
}

static VOID DxgkpContextOrderCommitClaimedPacket(_Inout_ PVIDSCH_DMA_PACKET Packet, _In_ NTSTATUS SubmissionStatus)
{
    PDXGKRNL_CONTEXT Context;
    DXGMMS2_CONTEXT_STREAM_INTERFACE_V1 Interface;
    NTSTATUS AbortStatus;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Packet != NULL && Packet->ContextOrderOperation != NULL && InterlockedCompareExchange(&Packet->ContextOrderState, 0, 0) == VIDSCH_CONTEXT_ORDER_COMPLETING);
    if (Packet == NULL || Packet->ContextOrderOperation == NULL)
        return;
    Context = Packet->Context;
    Status = DxgkpContextOrderCaptureInterface(Context, FALSE, &Interface);
    if (NT_SUCCESS(Status) && Interface.CommitAction != NULL)
        Status = Interface.CommitAction(Interface.AdapterHandle, Context->Mms2ContextStream, Packet->ContextOrderSequence, Packet->ContextOrderClaimToken, SubmissionStatus);
    Packet->ContextOrderClaimToken = 0;
    InterlockedExchange(&Packet->ContextOrderState, NT_SUCCESS(SubmissionStatus) && NT_SUCCESS(Status) ? VIDSCH_CONTEXT_ORDER_SUBMITTED : VIDSCH_CONTEXT_ORDER_TERMINAL);
    AbortStatus = (NTSTATUS)InterlockedCompareExchange((volatile LONG *)&Packet->ContextOrderAbortStatus, 0, 0);
    if (InterlockedCompareExchange(&Packet->ContextOrderState, 0, 0) == VIDSCH_CONTEXT_ORDER_SUBMITTED && AbortStatus != STATUS_PENDING)
        DxgkContextOrderCompletePacket(Packet, AbortStatus);
    DxgkContextOrderScheduleReferenced(Context);
}

VOID DxgkContextOrderCommitPacket(_Inout_ PVIDSCH_DMA_PACKET Packet, _In_ NTSTATUS SubmissionStatus)
{
    PAGED_CODE();
    if (Packet == NULL || Packet->ContextOrderOperation == NULL || InterlockedCompareExchange(&Packet->ContextOrderState, VIDSCH_CONTEXT_ORDER_COMPLETING, VIDSCH_CONTEXT_ORDER_DISPATCHING) != VIDSCH_CONTEXT_ORDER_DISPATCHING)
        return;
    DxgkpContextOrderCommitClaimedPacket(Packet, SubmissionStatus);
}

VOID DxgkContextOrderCompletePacket(_Inout_ PVIDSCH_DMA_PACKET Packet, _In_ NTSTATUS CompletionStatus)
{
    PDXGKRNL_CONTEXT Context;

    if (Packet == NULL || CompletionStatus == STATUS_PENDING || InterlockedCompareExchangePointer(&Packet->ContextOrderOperation, NULL, NULL) == NULL)
        return;
    Context = Packet->Context;
    if ((NTSTATUS)InterlockedCompareExchange((volatile LONG *)&Packet->ContextOrderCompletionStatus, (LONG)CompletionStatus, (LONG)STATUS_PENDING) == STATUS_PENDING)
    {
        KeMemoryBarrier();
        InterlockedExchange(&Packet->ContextOrderCompletionPending, 1);
    }
    DxgkContextOrderScheduleReferenced(Context);
}

VOID DxgkContextOrderAbortPacket(_Inout_ PVIDSCH_DMA_PACKET Packet, _In_ NTSTATUS AbortStatus)
{
    LONG State;

    if (Packet == NULL || AbortStatus == STATUS_PENDING || NT_SUCCESS(AbortStatus) || InterlockedCompareExchangePointer(&Packet->ContextOrderOperation, NULL, NULL) == NULL)
        return;
    (VOID)InterlockedCompareExchange((volatile LONG *)&Packet->ContextOrderAbortStatus, (LONG)AbortStatus, (LONG)STATUS_PENDING);
    AbortStatus = (NTSTATUS)InterlockedCompareExchange((volatile LONG *)&Packet->ContextOrderAbortStatus, 0, 0);
    for (;;)
    {
        State = InterlockedCompareExchange(&Packet->ContextOrderState, 0, 0);
        if (State == VIDSCH_CONTEXT_ORDER_ADMITTED)
        {
            DxgkContextOrderScheduleReferenced((PDXGKRNL_CONTEXT)Packet->Context);
            return;
        }
        if (State == VIDSCH_CONTEXT_ORDER_CLAIMED || State == VIDSCH_CONTEXT_ORDER_DISPATCHING)
        {
            if (KeGetCurrentIrql() > APC_LEVEL)
            {
                DxgkContextOrderScheduleReferenced((PDXGKRNL_CONTEXT)Packet->Context);
                return;
            }
            if (InterlockedCompareExchange(&Packet->ContextOrderState, VIDSCH_CONTEXT_ORDER_COMPLETING, State) != State)
                continue;
            DxgkpContextOrderCommitClaimedPacket(Packet, AbortStatus);
            return;
        }
        if (State == VIDSCH_CONTEXT_ORDER_SUBMITTED)
        {
            DxgkContextOrderCompletePacket(Packet, AbortStatus);
            return;
        }
        if (State == VIDSCH_CONTEXT_ORDER_TERMINAL)
            DxgkContextOrderScheduleReferenced((PDXGKRNL_CONTEXT)Packet->Context);
        return;
    }
}

/*
 * Phase-2 operations retain their client payload until dxgmms2 returns the
 * corresponding retirement record.  The lifecycle plumbing can already
 * drain records before the first live operation is admitted, so zero tags
 * are deliberately harmless.  Nonzero tags are handled by the operation
 * owner added in this module; silently discarding one would leak retained
 * synchronization objects or a scheduler packet.
 */
VOID
DxgkContextOrderRetire(
    _Inout_ PDXGKRNL_CONTEXT Context,
    _In_ const DXGMMS2_CONTEXT_RETIREMENT_V1 *Retirement)
{
    PDXGK_CONTEXT_ORDER_OPERATION Operation = NULL;
    PDXGK_CONTEXT_ORDER_MARKER Marker = NULL;
    PLIST_ENTRY Entry;
    KIRQL OldIrql;
    ULONG Index;

    if (Retirement == NULL || Retirement->ClientTag == 0)
        return;
    if (Context == NULL)
    {
        DPRINT1("DXGKRNL: invalid context retirement tag %I64u sequence %I64u\n", Retirement->ClientTag, Retirement->Sequence);
        ASSERT(FALSE);
        return;
    }
    KeAcquireSpinLock(&Context->StreamLock, &OldIrql);
    for (Entry = Context->StreamOperationList.Flink; Entry != &Context->StreamOperationList; Entry = Entry->Flink)
    {
        PDXGK_CONTEXT_ORDER_MARKER Candidate = CONTAINING_RECORD(Entry, DXGK_CONTEXT_ORDER_MARKER, ContextEntry);

        if ((ULONGLONG)(ULONG_PTR)Candidate->Operation == Retirement->ClientTag && Candidate->Sequence == Retirement->Sequence)
        {
            Marker = Candidate;
            Operation = Candidate->Operation;
            RemoveEntryList(&Marker->ContextEntry);
            InitializeListHead(&Marker->ContextEntry);
            if (Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WAIT)
            {
                LONG WaitCount = InterlockedDecrement(&Context->StreamWaitOperationCount);

                ASSERT(WaitCount >= 0);
            }
            if (Operation->FixedFence)
            {
                LONG FixedCount = InterlockedDecrement(&Context->StreamFixedFenceCount);

                ASSERT(FixedCount >= 0);
            }
            break;
        }
    }
    KeReleaseSpinLock(&Context->StreamLock, OldIrql);
    if (Marker == NULL || Operation == NULL || Operation->Signature != DXGK_CONTEXT_ORDER_OPERATION_SIGNATURE)
    {
        DPRINT1("DXGKRNL: unmatched context retirement tag %I64u sequence %I64u\n", Retirement->ClientTag, Retirement->Sequence);
        ASSERT(FALSE);
        return;
    }
    ASSERT(Marker->Context == Context);
    if (Operation->TraceStream.Epoch && Marker == &Operation->Markers[0])
        DxgPresentTraceContextEnd(Operation->TraceStream, Context->NodeOrdinal,
                                 Operation->Type == DXGK_CONTEXT_ORDER_TYPE_WAIT ? 1 : 2);
    Marker->Context = NULL;
    if (Marker == &Operation->Markers[0])
    {
        LONG64 Before = InterlockedExchangeAdd64(&Context->Device->ProcessRecord->QueuedOrderBytes, -(LONG64)Operation->ChargedBytes);

        ASSERT(Before >= Operation->ChargedBytes);
        UNREFERENCED_PARAMETER(Before);
    }
    /* The context reference below keeps the ledger's device. */
    DxgkDeviceWorkCoreComplete(&Operation->IdleItem);
    if (!NT_SUCCESS(Retirement->TerminalStatus) && NT_SUCCESS(Operation->TerminalStatus))
        Operation->TerminalStatus = Retirement->TerminalStatus;
    if (Operation->RetireCallback != NULL)
        Operation->RetireCallback(Operation, Retirement);
    if (Operation->RetireSignalCount != 0)
        DxgkpContextOrderRunRetireSignals(Context, Operation, Retirement->TerminalStatus);
    DxgkDereferenceContext(Context);
    if (InterlockedDecrement(&Operation->RemainingRetirements) != 0)
        return;
    for (Index = 0; Index < Operation->MarkerCount; ++Index)
        ASSERT(Operation->Markers[Index].Context == NULL && IsListEmpty(&Operation->Markers[Index].ContextEntry));
    if (Operation->ReleaseCallback != NULL)
        Operation->ReleaseCallback(Operation);
    Operation->Signature = 0;
    ExFreePoolWithTag(Operation, DXGK_CONTEXT_ORDER_OPERATION_TAG);
}
