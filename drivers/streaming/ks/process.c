/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Processing control of AVStream filters and pins
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "avstream.h"

#define KSAV_PROCESS_TAG 'rPsK'

C_ASSERT(KSPIN_FLAG_DISPATCH_LEVEL_PROCESSING == KSFILTER_FLAG_DISPATCH_LEVEL_PROCESSING);
C_ASSERT(KSPIN_FLAG_CRITICAL_PROCESSING == KSFILTER_FLAG_CRITICAL_PROCESSING);
C_ASSERT(KSPIN_FLAG_HYPERCRITICAL_PROCESSING == KSFILTER_FLAG_HYPERCRITICAL_PROCESSING);

static WORKER_THREAD_ROUTINE KspProcessWorker;

/* An AND gate counts the inputs that are off, an OR gate those that are on, so a new input changes neither of them */
VOID
KspConnectInput(
    _Inout_ PKSAV_INPUT Input,
    _In_ PKSGATE Gate,
    _In_ BOOLEAN Or)
{
    ASSERT(Input->Gate == NULL);
    Input->Gate = Gate;
    Input->Or = Or;
    Input->On = !Or;
}

VOID
KspSetInput(
    _Inout_ PKSAV_INPUT Input,
    _In_ BOOLEAN On)
{
    if (Input->Gate == NULL || Input->On == On)
        return;
    Input->On = On;
    if (On)
        KsGateTurnInputOn(Input->Gate);
    else
        KsGateTurnInputOff(Input->Gate);
}

VOID
KspDisconnectInput(
    _Inout_ PKSAV_INPUT Input)
{
    KspSetInput(Input, !Input->Or);
    Input->Gate = NULL;
}

VOID
KspInitializeProcessor(
    _Out_ PKSAV_PROCESSOR Processor,
    _In_ PKSAV_OBJECT Object,
    _In_ ULONG Flags)
{
    PAGED_CODE();
    RtlZeroMemory(Processor, sizeof(*Processor));
    KsGateInitializeAnd(&Processor->Gate, NULL);
    Processor->Object = Object;
    Processor->Flags = Flags;
    ExInitializeFastMutex(&Processor->Mutex);
    ExInitializeRundownProtection(&Processor->Rundown);
    ExInitializeWorkItem(&Processor->WorkItem, KspProcessWorker, Processor);
}

VOID
KspDeleteProcessor(
    _Inout_ PKSAV_PROCESSOR Processor)
{
    PAGED_CODE();
    KsGateTurnInputOff(&Processor->Gate);
    ExWaitForRundownProtectionRelease(&Processor->Rundown);
    ASSERT(Processor->Queued == 0);
}

/* A pin is processed with its filter when the filter has a process routine */
PKSAV_PROCESSOR
KspPinProcessor(
    _In_ PKSAV_PIN Pin)
{
    return Pin->Filter->Processor.FilterRoutine != NULL ? &Pin->Filter->Processor : &Pin->Processor;
}

/* What happens at dispatch level is over when every processor has run the DPCs it had */
VOID
KspAcquireProcessing(
    _Inout_ PKSAV_PROCESSOR Processor)
{
    KspAcquireMutex(&Processor->Mutex);
    if ((Processor->Flags & KSPIN_FLAG_DISPATCH_LEVEL_PROCESSING) == 0)
        return;
    KsGateTurnInputOff(&Processor->Gate);
    KeFlushQueuedDpcs();
}

VOID
KspReleaseProcessing(
    _Inout_ PKSAV_PROCESSOR Processor)
{
    LONG Deferred;

    Deferred = InterlockedExchange(&Processor->Deferred, 0);
    if ((Processor->Flags & KSPIN_FLAG_DISPATCH_LEVEL_PROCESSING) != 0)
    {
        KsGateTurnInputOn(&Processor->Gate);
        Deferred |= InterlockedExchange(&Processor->Missed, 0);
    }
    KspReleaseMutex(&Processor->Mutex);
    if (Deferred != 0)
        KspAttemptProcessing(Processor, TRUE);
}

/* The process pins of a filter are the leading edges of its queues */
static
BOOLEAN
KspPrepareProcessPin(
    _In_ PKSAV_PIN Pin)
{
    PKSPROCESSPIN Process = &Pin->ProcessPin;
    PKSSTREAM_POINTER Pointer;

    ASSERT(Process->Pin == &Pin->Public);
    Process->StreamPointer = NULL;
    Process->Data = NULL;
    Process->BytesAvailable = 0;
    Process->BytesUsed = 0;
    Process->Flags = 0;
    Process->Terminate = FALSE;
    if (Pin->Queue == NULL)
        return FALSE;
    if (Pin->CopySource != NULL)
        return KspQueueHasFrames(Pin->Queue);

    Pointer = KsPinGetLeadingEdgeStreamPointer(&Pin->Public, KSSTREAM_POINTER_STATE_LOCKED);
    if (Pointer == NULL)
        return FALSE;
    Process->StreamPointer = Pointer;
    Process->Data = Pointer->Offset->Data;
    Process->BytesAvailable = Pointer->Offset->Remaining;
    if (Pin->Public.DataFlow == KSPIN_DATAFLOW_IN)
        Process->Flags = Pointer->StreamHeader->OptionsFlags;
    return TRUE;
}

static
VOID
KspFinishProcessPin(
    _In_ PKSAV_PIN Pin)
{
    PKSPROCESSPIN Process = &Pin->ProcessPin;
    PKSSTREAM_POINTER Pointer = Process->StreamPointer;
    BOOLEAN Input = Pin->Public.DataFlow == KSPIN_DATAFLOW_IN;
    ULONG Used = Process->BytesUsed;

    if (Pointer == NULL)
        return;
    ASSERT(Used <= Process->BytesAvailable);
    Process->StreamPointer = NULL;
    if (Used == 0 && !Process->Terminate)
    {
        KsStreamPointerUnlock(Pointer, FALSE);
        return;
    }
    if (!Input && (Pin->Flags & KSPIN_FLAG_GENERATE_MAPPINGS) == 0)
        Pointer->StreamHeader->DataUsed += Used;
    KsStreamPointerAdvanceOffsetsAndUnlock(Pointer, Input ? Used : 0, Input ? 0 : Used, Process->Terminate);
}

static
BOOLEAN
KspNeedsFrames(
    _In_ PKSAV_PIN Pin)
{
    return (Pin->Flags & (KSPIN_FLAG_FRAMES_NOT_REQUIRED_FOR_PROCESSING | KSPIN_FLAG_SOME_FRAMES_REQUIRED_FOR_PROCESSING)) == 0 &&
           Pin->FrameReturn == NULL && Pin->Queue != NULL;
}

BOOLEAN
NTAPI
KsProcessPinUpdate(
    _In_ PKSPROCESSPIN ProcessPin)
{
    PKSAV_PIN Pin = KspPin(ProcessPin->Pin);

    ASSERT(ProcessPin == &Pin->ProcessPin);
    KspFinishProcessPin(Pin);
    if (Pin->ProcessState < ((Pin->Flags & KSPIN_FLAG_PROCESS_IN_RUN_STATE_ONLY) != 0 ? KSSTATE_RUN : KSSTATE_PAUSE))
        return FALSE;
    return KspPrepareProcessPin(Pin) || !KspNeedsFrames(Pin);
}

typedef
BOOLEAN
KSAV_VISIT(
    _In_ PKSAV_PIN Pin,
    _Inout_opt_ PVOID Context);

/* Stops at the first pin for which the routine returns FALSE */
static
BOOLEAN
KspVisitProcessPins(
    _In_ PKSAV_FILTER Filter,
    _In_ KSAV_VISIT *Visit,
    _Inout_opt_ PVOID Context)
{
    ULONG i, j;

    for (i = 0; i < Filter->PinTypesCount; i++)
    {
        for (j = 0; j < Filter->ProcessIndex[i].Count; j++)
        {
            if (!Visit(KspPin(Filter->ProcessIndex[i].Pins[j]->Pin), Context))
                return FALSE;
        }
    }
    return TRUE;
}

static
BOOLEAN
KspVisitPrepare(
    _In_ PKSAV_PIN Pin,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return KspPrepareProcessPin(Pin) || !KspNeedsFrames(Pin);
}

static
BOOLEAN
KspVisitFinish(
    _In_ PKSAV_PIN Pin,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    KspFinishProcessPin(Pin);
    return TRUE;
}

static
BOOLEAN
KspVisitReadyOutput(
    _In_ PKSAV_PIN Pin,
    _Inout_opt_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return Pin->Public.DataFlow != KSPIN_DATAFLOW_OUT || !KspNeedsFrames(Pin) || KspQueueHasFrames(Pin->Queue);
}

static
BOOLEAN
KspVisitForward(
    _In_ PKSAV_PIN Pin,
    _Inout_opt_ PVOID Context)
{
    if (Pin->Public.DataFlow == KSPIN_DATAFLOW_OUT && Pin->Queue != NULL && Pin->CopySource == NULL)
        KspForwardEmptyFrame(Pin->Queue, *(PULONG)Context);
    return TRUE;
}

/* A sample without data is only its options; unless the filter wants to see it, the output pins pass them on */
static
BOOLEAN
KspVisitEmpty(
    _In_ PKSAV_PIN Pin,
    _Inout_opt_ PVOID Context)
{
    ULONG Options;

    UNREFERENCED_PARAMETER(Context);

    if (Pin->Public.DataFlow != KSPIN_DATAFLOW_IN || Pin->Queue == NULL)
        return TRUE;
    while (KspIsFrameEmpty(Pin->Queue, &Options))
    {
        if (!KspVisitProcessPins(Pin->Filter, KspVisitReadyOutput, NULL))
            return FALSE;
        KspVisitProcessPins(Pin->Filter, KspVisitForward, &Options);
        KspForwardEmptyFrame(Pin->Queue, 0);
    }
    return TRUE;
}

/* TODO: InPlaceCounterpart stays NULL, because input and output pins never share the frames of a pipe */
static
NTSTATUS
KspProcessFilter(
    _In_ PKSAV_FILTER Filter)
{
    NTSTATUS Status = STATUS_PENDING;
    BOOLEAN Ready;

    if ((Filter->Processor.Flags & KSFILTER_FLAG_RECEIVE_ZERO_LENGTH_SAMPLES) == 0 && !KspVisitProcessPins(Filter, KspVisitEmpty, NULL))
        return Status;
    Ready = KspVisitProcessPins(Filter, KspVisitPrepare, NULL);
    if (Ready)
        Status = Filter->Processor.FilterRoutine(&Filter->Public, Filter->ProcessIndex);
    KspVisitProcessPins(Filter, KspVisitFinish, NULL);
    return Status;
}

static
NTSTATUS
KspCallProcess(
    _In_ PKSAV_PROCESSOR Processor)
{
    NTSTATUS Status;
    KIRQL Irql = KeGetCurrentIrql();

    if (Processor->FilterRoutine != NULL)
        Status = KspProcessFilter(KspFilter(KspPublic(Processor->Object)));
    else
        Status = Processor->PinRoutine(&KspPin(KspPublic(Processor->Object))->Public);
    ASSERT(KeGetCurrentIrql() == Irql);
    DBG_UNREFERENCED_LOCAL_VARIABLE(Irql);
    return Status;
}

/*
 * The thread that captures the gate processes. An attempt that comes while another thread does is noted before the gate is
 * tried, so that either this thread captures it or the other one sees the note after it has opened the gate again.
 */
static
VOID
KspProcess(
    _Inout_ PKSAV_PROCESSOR Processor)
{
    BOOLEAN Locked = KeGetCurrentIrql() == PASSIVE_LEVEL;
    NTSTATUS Status;

    ASSERT(Locked || (Processor->Flags & KSPIN_FLAG_DISPATCH_LEVEL_PROCESSING) != 0);
    if (Locked && KspOwnsMutex(&Processor->Mutex))
    {
        InterlockedExchange(&Processor->Deferred, 1);
        return;
    }
    if (Locked)
        KspAcquireMutex(&Processor->Mutex);

    InterlockedExchange(&Processor->Missed, 1);
    while (KsGateCaptureThreshold(&Processor->Gate))
    {
        InterlockedExchange(&Processor->Missed, 0);
        Status = KspCallProcess(Processor);
        KsGateTurnInputOn(&Processor->Gate);
        if (Status != STATUS_SUCCESS && InterlockedExchange(&Processor->Missed, 0) == 0)
            break;
    }
    if (Locked)
        KspReleaseMutex(&Processor->Mutex);
}

static
VOID
NTAPI
KspProcessWorker(
    _In_ PVOID Context)
{
    PKSAV_PROCESSOR Processor = Context;

    InterlockedExchange(&Processor->Queued, 0);
    KspProcess(Processor);
    ExReleaseRundownProtection(&Processor->Rundown);
}

VOID
KspAttemptProcessing(
    _Inout_ PKSAV_PROCESSOR Processor,
    _In_ BOOLEAN Asynchronous)
{
    WORK_QUEUE_TYPE Queue = DelayedWorkQueue;
    KIRQL Irql = KeGetCurrentIrql();

    ASSERT(Irql <= DISPATCH_LEVEL);
    if (Processor->FilterRoutine == NULL && Processor->PinRoutine == NULL)
        return;
    KeMemoryBarrier();
    if (!KsGateGetStateUnsafe(&Processor->Gate) && ReadNoFence(&Processor->Missed) != 0)
        return;
    if (!ExAcquireRundownProtection(&Processor->Rundown))
        return;

    if (!Asynchronous && (Irql == PASSIVE_LEVEL || (Processor->Flags & KSPIN_FLAG_DISPATCH_LEVEL_PROCESSING) != 0))
    {
        KspProcess(Processor);
        ExReleaseRundownProtection(&Processor->Rundown);
        return;
    }
    if (InterlockedExchange(&Processor->Queued, 1) != 0)
    {
        ExReleaseRundownProtection(&Processor->Rundown);
        return;
    }
    if ((Processor->Flags & KSPIN_FLAG_HYPERCRITICAL_PROCESSING) != 0)
        Queue = HyperCriticalWorkQueue;
    else if ((Processor->Flags & KSPIN_FLAG_CRITICAL_PROCESSING) != 0)
        Queue = CriticalWorkQueue;
    ExQueueWorkItem(&Processor->WorkItem, Queue);
}

VOID
KspInitializePinType(
    _In_ PKSAV_FILTER Filter,
    _Inout_ PKSAV_PIN_TYPE PinType,
    _In_ const KSPIN_DESCRIPTOR_EX *Descriptor)
{
    PKSGATE Gate = &Filter->Processor.Gate;

    PAGED_CODE();
    if (Filter->Processor.FilterRoutine == NULL)
        return;
    KspConnectInput(&PinType->Necessary, Gate, FALSE);
    KspSetInput(&PinType->Necessary, Descriptor->InstancesNecessary == 0);
    if ((Descriptor->Flags & KSPIN_FLAG_PROCESS_IF_ANY_IN_RUN_STATE) != 0)
        KspConnectInput(&PinType->AnyRunning, Gate, FALSE);
    if ((Descriptor->Flags & KSPIN_FLAG_SOME_FRAMES_REQUIRED_FOR_PROCESSING) != 0)
        KsGateInitializeOr(&PinType->AnyFrames, Gate);
}

/* The first pin of a splitter that takes part in processing is the one the driver fills, the others get copies */
static
VOID
KspReplaceProcessPins(
    _In_ PKSAV_FILTER Filter,
    _Inout_ PKSAV_PIN_TYPE Type,
    _In_ ULONG PinId,
    _In_reads_opt_(Count) PKSPROCESSPIN *Pins,
    _In_ ULONG Count)
{
    PKSPROCESSPIN *Old = Type->ProcessPins;
    PKSAV_PIN Pin;
    KIRQL OldIrql;
    ULONG i;

    KeAcquireSpinLock(&Filter->SplitLock, &OldIrql);
    Type->ProcessPins = Pins;
    Type->ProcessPinsCount = Count;
    for (i = 0; i < Count; i++)
    {
        Pin = KspPin(Pins[i]->Pin);
        Pin->CopySource = i != 0 && (Pin->Flags & KSPIN_FLAG_SPLITTER) != 0 ? KspPin(Pins[0]->Pin) : NULL;
        Pin->ProcessPin.CopySource = Pin->CopySource != NULL ? Pins[0] : NULL;
    }
    KeReleaseSpinLock(&Filter->SplitLock, OldIrql);
    Filter->ProcessIndex[PinId].Pins = Pins;
    Filter->ProcessIndex[PinId].Count = Count;
    if (Old != NULL)
        ExFreePoolWithTag(Old, KSAV_PROCESS_TAG);
}

static
NTSTATUS
KspListProcessPin(
    _In_ PKSAV_PIN Pin,
    _In_ BOOLEAN Add)
{
    PKSAV_PIN_TYPE Type = Pin->PinType;
    ULONG Count = Add ? Type->ProcessPinsCount + 1 : Type->ProcessPinsCount - 1, i, Next = 0;
    PKSPROCESSPIN *Pins = NULL;

    ASSERT(Add || Type->ProcessPinsCount != 0);
    if (Count != 0)
    {
        Pins = ExAllocatePoolWithTag(NonPagedPoolNx, Count * sizeof(*Pins), KSAV_PROCESS_TAG);
        if (Pins == NULL)
            return STATUS_INSUFFICIENT_RESOURCES;
        for (i = 0; i < Type->ProcessPinsCount; i++)
        {
            if (Type->ProcessPins[i] != &Pin->ProcessPin)
                Pins[Next++] = Type->ProcessPins[i];
        }
        if (Add)
            Pins[Next++] = &Pin->ProcessPin;
        ASSERT(Next == Count);
    }
    KspReplaceProcessPins(Pin->Filter, Type, Pin->Public.Id, Pins, Count);
    return STATUS_SUCCESS;
}

/* A pin that cannot leave the table for lack of memory moves the others down in it */
static
VOID
KspUnlistProcessPin(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_PIN_TYPE Type = Pin->PinType;
    KIRQL OldIrql;
    ULONG i, Next = 0;

    if (NT_SUCCESS(KspListProcessPin(Pin, FALSE)))
        return;
    KeAcquireSpinLock(&Pin->Filter->SplitLock, &OldIrql);
    for (i = 0; i < Type->ProcessPinsCount; i++)
    {
        if (Type->ProcessPins[i] != &Pin->ProcessPin)
            Type->ProcessPins[Next++] = Type->ProcessPins[i];
    }
    Type->ProcessPinsCount = Next;
    for (i = 0; i < Next; i++)
    {
        if (KspPin(Type->ProcessPins[i]->Pin)->CopySource != NULL)
        {
            KspPin(Type->ProcessPins[i]->Pin)->CopySource = i != 0 ? KspPin(Type->ProcessPins[0]->Pin) : NULL;
            Type->ProcessPins[i]->CopySource = i != 0 ? Type->ProcessPins[0] : NULL;
        }
    }
    KeReleaseSpinLock(&Pin->Filter->SplitLock, OldIrql);
    Pin->Filter->ProcessIndex[Pin->Public.Id].Count = Next;
}

static
VOID
KspBindFrames(
    _In_ PKSAV_PIN Pin)
{
    PKSAV_FILTER Filter = Pin->Filter;

    if (Pin->FrameReturn != NULL)
        return;
    if (Filter->Processor.FilterRoutine == NULL)
        KspConnectFramesInput(Pin, &Pin->Processor.Gate, FALSE);
    else if (Pin->AttachedGate != NULL)
        KspConnectFramesInput(Pin, Pin->AttachedGate, Pin->AttachedOr);
    else if ((Pin->Flags & KSPIN_FLAG_SOME_FRAMES_REQUIRED_FOR_PROCESSING) != 0)
        KspConnectFramesInput(Pin, &Pin->PinType->AnyFrames, TRUE);
    else if ((Pin->Flags & KSPIN_FLAG_FRAMES_NOT_REQUIRED_FOR_PROCESSING) == 0)
        KspConnectFramesInput(Pin, &Filter->Processor.Gate, FALSE);
}

static
KSSTATE
KspMinimumState(
    _In_ PKSAV_PIN Pin)
{
    return (Pin->Flags & KSPIN_FLAG_PROCESS_IN_RUN_STATE_ONLY) != 0 ? KSSTATE_RUN : KSSTATE_PAUSE;
}

/* A stopped pin takes no part in the processing of its filter; any other pin holds it up until it is ready as well */
NTSTATUS
KspSetProcessState(
    _In_ PKSAV_PIN Pin,
    _In_ KSSTATE State)
{
    BOOLEAN WasBound = Pin->ProcessState != KSSTATE_STOP, Bound = State != KSSTATE_STOP, Ready;
    BOOLEAN WithFilter = Pin->Filter->Processor.FilterRoutine != NULL;
    PKSAV_PROCESSOR Processor = KspPinProcessor(Pin);
    PKSAV_PIN_TYPE Type = Pin->PinType;
    NTSTATUS Status = STATUS_SUCCESS;

    PAGED_CODE();
    ASSERT(KspOwnsMutex(&Pin->Filter->ControlMutex));

    KspAcquireProcessing(Processor);
    if (Bound && !WasBound)
        Status = KspListProcessPin(Pin, TRUE);
    if (!NT_SUCCESS(Status))
    {
        KspReleaseProcessing(Processor);
        return Status;
    }
    if (Bound && !WasBound)
        KspBindFrames(Pin);

    if (Pin->ProcessState >= KspMinimumState(Pin))
        Type->Ready--;
    if (Pin->ProcessState == KSSTATE_RUN)
        Type->Running--;
    Pin->ProcessState = State;
    Ready = State >= KspMinimumState(Pin);
    if (Ready)
        Type->Ready++;
    if (State == KSSTATE_RUN)
        Type->Running++;
    ASSERT(Type->Ready <= Type->Count);
    ASSERT(Type->Running <= Type->Ready);

    KspSetInput(&Pin->StateInput, Ready || (WithFilter && !Bound));
    KspSetInput(&Type->Necessary, Type->Ready >= Pin->Public.Descriptor->InstancesNecessary);
    KspSetInput(&Type->AnyRunning, Type->Ready == 0 || Type->Running != 0);
    if (!Bound && WasBound)
    {
        KspConnectFramesInput(Pin, NULL, FALSE);
        KspUnlistProcessPin(Pin);
    }
    KspReleaseProcessing(Processor);
    return STATUS_SUCCESS;
}

VOID
KspSplitFrame(
    _In_ PKSAV_PIN Pin,
    _In_ const KSSTREAM_HEADER *Header,
    _In_reads_bytes_(Header->DataUsed) const VOID *Data)
{
    PKSAV_PIN_TYPE Type = Pin->PinType;
    PKSAV_QUEUE Queue;
    KIRQL OldIrql;
    ULONG i;

    for (i = 1; ; i++)
    {
        Queue = NULL;
        KeAcquireSpinLock(&Pin->Filter->SplitLock, &OldIrql);
        if (i < Type->ProcessPinsCount && Type->ProcessPins[0] == &Pin->ProcessPin)
            Queue = KspPin(Type->ProcessPins[i]->Pin)->Queue;
        if (Queue != NULL)
            KspHoldQueue(Queue, TRUE);
        KeReleaseSpinLock(&Pin->Filter->SplitLock, OldIrql);
        if (Queue == NULL)
            return;

        /* FIXME: a copy is lost when the other pin has no frame for it, which only a pin-centric filter lets happen */
        KspReceiveCopy(Queue, Header, Data);
        KspHoldQueue(Queue, FALSE);
    }
}

PKSGATE
NTAPI
KsFilterGetAndGate(
    _In_ PKSFILTER Filter)
{
    return &KspFilter(Filter)->Processor.Gate;
}

PKSGATE
NTAPI
KsPinGetAndGate(
    _In_ PKSPIN Pin)
{
    return &KspPinProcessor(KspPin(Pin))->Gate;
}

static
BOOLEAN
KspIsGateAttached(
    _In_ PKSAV_FILTER Filter,
    _In_ PKSGATE Gate)
{
    PLIST_ENTRY Pins, Current;
    ULONG i;

    for (i = 0; i < Filter->PinTypesCount; i++)
    {
        Pins = &Filter->PinTypes[i]->Pins;
        for (Current = Pins->Flink; Current != Pins; Current = Current->Flink)
        {
            if (CONTAINING_RECORD(Current, KSAV_PIN, Object.SiblingEntry)->AttachedGate == Gate)
                return TRUE;
        }
    }
    return FALSE;
}

/* Pins can share a gate, which is an input of the gate of the filter once */
static
VOID
KspAttachGate(
    _In_ PKSPIN Public,
    _In_opt_ PKSGATE Gate,
    _In_ BOOLEAN Or)
{
    PKSAV_PIN Pin = KspPin(Public);
    PKSGATE FilterGate = &Pin->Filter->Processor.Gate, Old = Pin->AttachedGate;

    PAGED_CODE();
    ASSERT(Pin->ProcessState == KSSTATE_STOP);
    ASSERT((Pin->Flags & KSPIN_FLAG_SOME_FRAMES_REQUIRED_FOR_PROCESSING) == 0 || Gate == NULL);
    if (Gate == Old)
        return;

    Pin->AttachedGate = Gate;
    Pin->AttachedOr = Or;
    if (!KspIsFilterCentric(Pin->Filter))
        return;
    if (Old != NULL && Old->NextGate == FilterGate && !KspIsGateAttached(Pin->Filter, Old))
    {
        Old->NextGate = NULL;
        if (!KsGateGetStateUnsafe(Old))
            KsGateRemoveOffInputFromAnd(FilterGate);
    }
    if (Gate != NULL && Gate->NextGate == NULL)
    {
        if (!KsGateGetStateUnsafe(Gate))
            KsGateAddOffInputToAnd(FilterGate);
        Gate->NextGate = FilterGate;
    }
}

VOID
NTAPI
KsPinAttachAndGate(
    _In_ PKSPIN Pin,
    _In_opt_ PKSGATE AndGate)
{
    KspAttachGate(Pin, AndGate, FALSE);
}

VOID
NTAPI
KsPinAttachOrGate(
    _In_ PKSPIN Pin,
    _In_opt_ PKSGATE OrGate)
{
    KspAttachGate(Pin, OrGate, TRUE);
}

VOID
NTAPI
KsFilterAcquireProcessingMutex(
    _In_ PKSFILTER Filter)
{
    KspAcquireProcessing(&KspFilter(Filter)->Processor);
}

VOID
NTAPI
KsFilterReleaseProcessingMutex(
    _In_ PKSFILTER Filter)
{
    KspReleaseProcessing(&KspFilter(Filter)->Processor);
}

VOID
NTAPI
KsPinAcquireProcessingMutex(
    _In_ PKSPIN Pin)
{
    KspAcquireProcessing(KspPinProcessor(KspPin(Pin)));
}

VOID
NTAPI
KsPinReleaseProcessingMutex(
    _In_ PKSPIN Pin)
{
    KspReleaseProcessing(KspPinProcessor(KspPin(Pin)));
}

VOID
NTAPI
KsFilterAttemptProcessing(
    _In_ PKSFILTER Filter,
    _In_ BOOLEAN Asynchronous)
{
    KspAttemptProcessing(&KspFilter(Filter)->Processor, Asynchronous);
}

VOID
NTAPI
KsPinAttemptProcessing(
    _In_ PKSPIN Pin,
    _In_ BOOLEAN Asynchronous)
{
    KspAttemptProcessing(KspPinProcessor(KspPin(Pin)), Asynchronous);
}

VOID
NTAPI
KsPinGetCopyRelationships(
    _In_ PKSPIN Pin,
    _Out_ PKSPIN *CopySource,
    _Out_ PKSPIN *DelegateBranch)
{
    PKSAV_PIN Source = KspPin(Pin)->CopySource;

    /* TODO: pins of a splitter never share their frames, so there is no delegate branch */
    *CopySource = Source != NULL ? &Source->Public : NULL;
    *DelegateBranch = NULL;
}
