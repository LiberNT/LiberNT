/*
 * PROJECT:     LiberNT USB Port Driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Interrupts of the controller, their DPC and the soft interrupts that miniports ask for
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "usbport.h"
#include "endpoint.h"

#define NDEBUG
#include <debug.h>

/* USBPORT_DEVICE_EXTENSION.IsrDpcCounter */
#define USBPORT_SOFT_INTERRUPT_NONE    (-1)
#define USBPORT_SOFT_INTERRUPT_PENDING 0

/* At least one frame ends in this time, in 100 ns */
#define USBPORT_SOFT_INTERRUPT_DELAY 20000

VOID
NTAPI
USBPORT_MiniportInterrupts(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ BOOLEAN IsEnable)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsLocked = !(Packet->MiniPortFlags & USB_MINIPORT_FLAGS_NOT_LOCK_INT);
    KIRQL OldIrql;

    KeAcquireSpinLock(&FdoExtension->MiniportInterruptsSpinLock, &OldIrql);
    if (IsLocked)
        KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);

    /* USBPORT_InterruptService refuses an interrupt that comes while the flag is not set */
    if (IsEnable)
    {
        InterlockedOr((PLONG)&FdoExtension->Flags, USBPORT_FLAG_INTERRUPT_ENABLED);
        Packet->EnableInterrupts(FdoExtension->MiniPortExt);
    }
    else
    {
        Packet->DisableInterrupts(FdoExtension->MiniPortExt);
        InterlockedAnd((PLONG)&FdoExtension->Flags, ~USBPORT_FLAG_INTERRUPT_ENABLED);
    }

    if (IsLocked)
        KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
    KeReleaseSpinLock(&FdoExtension->MiniportInterruptsSpinLock, OldIrql);
}

/* USBPORT_StopIsrDpcRundown waits for everybody who got TRUE here */
static
BOOLEAN
USBPORT_AcquireIsrDpcRundown(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    LONG State = ReadAcquire(&FdoExtension->IsrDpcRundownState);
    LONG Seen;

    while (!(State & USBPORT_ISR_DPC_RUNDOWN_STOPPING))
    {
        Seen = InterlockedCompareExchange(&FdoExtension->IsrDpcRundownState, State + 1, State);
        if (Seen == State)
            return TRUE;
        State = Seen;
    }

    return FALSE;
}

/* No event can be set from an interrupt: USBPORT_StopIsrDpcRundown looks itself once no interrupt runs any more */
static
VOID
USBPORT_ReleaseIsrDpcRundown(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    LONG State = InterlockedDecrement(&FdoExtension->IsrDpcRundownState);

    if (State == USBPORT_ISR_DPC_RUNDOWN_STOPPING && KeGetCurrentIrql() <= DISPATCH_LEVEL)
        KeSetEvent(&FdoExtension->IsrDpcRundownEvent, IO_NO_INCREMENT, FALSE);
}

/* USBPORT_IsrDpc releases the rundown. Returns FALSE when it is queued already or the controller stops */
static
BOOLEAN
USBPORT_QueueIsrDpc(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ BOOLEAN IsSoftInterrupt)
{
    if (!USBPORT_AcquireIsrDpcRundown(FdoExtension))
        return FALSE;

    if (KeInsertQueueDpc(&FdoExtension->IsrDpc, NULL, UlongToPtr(IsSoftInterrupt)))
        return TRUE;

    USBPORT_ReleaseIsrDpcRundown(FdoExtension);
    return FALSE;
}

static
VOID
NTAPI
USBPORT_SoftInterruptDpc(
    _In_ PRKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = ((PDEVICE_OBJECT)DeferredContext)->DeviceExtension;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    if (!USBPORT_QueueIsrDpc(FdoExtension, TRUE))
        InterlockedExchange(&FdoExtension->IsrDpcCounter, USBPORT_SOFT_INTERRUPT_NONE);
}

VOID
USBPORT_StartIsrDpcRundown(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    ASSERT(FdoExtension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING);

    KeInitializeTimer(&FdoExtension->TimerSoftInterrupt);
    KeInitializeDpc(&FdoExtension->SoftInterruptDpc, USBPORT_SoftInterruptDpc, FdoExtension->CommonExtension.SelfDevice);
    InterlockedExchange(&FdoExtension->IsrDpcCounter, USBPORT_SOFT_INTERRUPT_NONE);

    KeClearEvent(&FdoExtension->IsrDpcRundownEvent);
    InterlockedExchange(&FdoExtension->IsrDpcRundownState, 0);
}

static
BOOLEAN
NTAPI
USBPORT_IsrDpcSynchronizeRoutine(
    _In_ PVOID Context)
{
    UNREFERENCED_PARAMETER(Context);
    return TRUE;
}

/* Returns when no interrupt is being handled */
static
VOID
USBPORT_WaitForInterrupts(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PIO_INTERRUPT_MESSAGE_INFO MessageInfo = FdoExtension->InterruptMessageInfo;
    PKINTERRUPT InterruptObject;
    ULONG i;

    if (!MessageInfo)
    {
        if (FdoExtension->InterruptObject)
            KeSynchronizeExecution(FdoExtension->InterruptObject, USBPORT_IsrDpcSynchronizeRoutine, FdoExtension);
        return;
    }

    for (i = 0; i < MessageInfo->MessageCount; i++)
    {
        InterruptObject = MessageInfo->MessageInfo[i].InterruptObject;
        if (InterruptObject)
            KeSynchronizeExecution(InterruptObject, USBPORT_IsrDpcSynchronizeRoutine, FdoExtension);
    }
}

/* No DPC of an interrupt and no soft interrupt comes after it, until USBPORT_StartIsrDpcRundown */
VOID
USBPORT_StopIsrDpcRundown(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    InterlockedOr(&FdoExtension->IsrDpcRundownState, USBPORT_ISR_DPC_RUNDOWN_STOPPING);
    USBPORT_WaitForInterrupts(FdoExtension);

    if (KeRemoveQueueDpc(&FdoExtension->IsrDpc))
        USBPORT_ReleaseIsrDpcRundown(FdoExtension);

    if (ReadAcquire(&FdoExtension->IsrDpcRundownState) == USBPORT_ISR_DPC_RUNDOWN_STOPPING)
        KeSetEvent(&FdoExtension->IsrDpcRundownEvent, IO_NO_INCREMENT, FALSE);

    KeWaitForSingleObject(&FdoExtension->IsrDpcRundownEvent, Executive, KernelMode, FALSE, NULL);
    ASSERT(FdoExtension->IsrDpcRundownState == USBPORT_ISR_DPC_RUNDOWN_STOPPING);

    /* A controller that has never run has no timer yet */
    if (FdoExtension->SoftInterruptDpc.DeferredRoutine)
    {
        KeCancelTimer(&FdoExtension->TimerSoftInterrupt);
        KeFlushQueuedDpcs();
    }
}

/* The crash dump and the debugger poll the controller at HIGH_LEVEL, where no timer and no DPC runs */
static
BOOLEAN
USBPORT_IsControllerPolled(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    PUSBPORT_DUMP_CONTEXT DumpContext = FdoExtension->Aux.DumpContext;
    PUSBPORT_DUMP_CONTEXT KeyboardContext = FdoExtension->Aux.KeyboardContext;

    return (DumpContext && DumpContext->DumpMode) || (KeyboardContext && KeyboardContext->DumpMode);
}

static
VOID
USBPORT_RequestSoftInterrupt(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension)
{
    LARGE_INTEGER DueTime;

    if (USBPORT_IsControllerPolled(FdoExtension) || !USBPORT_AcquireIsrDpcRundown(FdoExtension))
        return;

    if (InterlockedCompareExchange(&FdoExtension->IsrDpcCounter, USBPORT_SOFT_INTERRUPT_PENDING, USBPORT_SOFT_INTERRUPT_NONE) ==
        USBPORT_SOFT_INTERRUPT_NONE)
    {
        DueTime.QuadPart = -USBPORT_SOFT_INTERRUPT_DELAY;
        KeSetTimer(&FdoExtension->TimerSoftInterrupt, DueTime, &FdoExtension->SoftInterruptDpc);
    }

    USBPORT_ReleaseIsrDpcRundown(FdoExtension);
}

VOID
NTAPI
USBPORT_InvalidateControllerHandler(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ ULONG Type)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    switch (Type)
    {
        /* TODO: the reset that the miniport asks for */
        case USBPORT_INVALIDATE_CONTROLLER_RESET:
        /* TODO: no miniport call any more, and the end of all transfers, before the removal IRP comes */
        case USBPORT_INVALIDATE_CONTROLLER_SURPRISE_REMOVE:
            USBPORT_SignalTransportChange(FdoExtension,
                                          USB_REGISTER_FOR_TRANSPORT_LATENCY_CHANGE | USB_REGISTER_FOR_TRANSPORT_BANDWIDTH_CHANGE);
            USBPORT_InvalidateTimeSyncGeneration(FdoExtension);
            break;

        case USBPORT_INVALIDATE_CONTROLLER_SOFT_INTERRUPT:
            USBPORT_RequestSoftInterrupt(FdoExtension);
            break;

        default:
            break;
    }
}

ULONG
NTAPI
USBPORT_InvalidateController(
    _In_ PVOID MiniPortExtension,
    _In_ ULONG Type)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = (PUSBPORT_DEVICE_EXTENSION)MiniPortExtension - 1;

    USBPORT_InvalidateControllerHandler(FdoExtension->CommonExtension.SelfDevice, Type);
    return 0;
}

/* The caller holds EndpointSpinLock */
static
BOOLEAN
USBPORT_IsStateReached(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _In_ PUSBPORT_ENDPOINT Endpoint)
{
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;
    BOOLEAN IsReached;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);

    if (USBPORT_IsEndpointLost(Endpoint))
        IsReached = TRUE;
    else if (USBPORT_EndpointHasAsyncState(Endpoint, Packet))
        IsReached = Packet->GetEndpointState(FdoExtension->MiniPortExt, Endpoint + 1) == Endpoint->StateNext;
    else
        IsReached = USBPORT_IsFrameOver(Endpoint->FrameNumber, Packet->Get32BitFrameNumber(FdoExtension->MiniPortExt));

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);

    return IsReached;
}

/* An endpoint that has not reached its state waits for the next frame, the ones behind it do not wait for it */
static
VOID
USBPORT_EndStateChanges(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ ULONG VisitType)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsReached, IsWaiting = FALSE;
    PUSBPORT_ENDPOINT Endpoint;
    PLIST_ENTRY Entry;
    ULONG Count = 0;

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->EpStateChangeSpinLock);
    for (Entry = FdoExtension->EpStateChangeList.Flink; Entry != &FdoExtension->EpStateChangeList; Entry = Entry->Flink)
        Count++;
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->EpStateChangeSpinLock);

    for (; Count; Count--)
    {
        Entry = ExInterlockedRemoveHeadList(&FdoExtension->EpStateChangeList, &FdoExtension->EpStateChangeSpinLock);
        if (!Entry)
            break;

        Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, StateChangeLink);

        KeAcquireSpinLockAtDpcLevel(&Endpoint->EndpointSpinLock);

        IsReached = USBPORT_IsStateReached(FdoExtension, Endpoint);
        if (IsReached)
        {
            KeAcquireSpinLockAtDpcLevel(&Endpoint->StateChangeSpinLock);
            Endpoint->StateLast = Endpoint->StateNext;
            KeReleaseSpinLockFromDpcLevel(&Endpoint->StateChangeSpinLock);
        }
        else
        {
            USBPORT_QueueEndpointStateChange(Endpoint);
            IsWaiting = TRUE;
        }

        KeReleaseSpinLockFromDpcLevel(&Endpoint->EndpointSpinLock);

        if (IsReached)
            USBPORT_InvalidateEndpointHandler(FdoDevice, Endpoint, VisitType);
    }

    if (IsWaiting)
    {
        KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportSpinLock);
        FdoExtension->MiniPortInterface->Packet.InterruptNextSOF(FdoExtension->MiniPortExt);
        KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportSpinLock);
    }
}

/* One that somebody else holds stays on the worker list. The pin keeps the others until USBPORT_DpcHandler is through */
static
VOID
USBPORT_LockActiveEndpoints(
    _In_ PUSBPORT_DEVICE_EXTENSION FdoExtension,
    _Out_ PLIST_ENTRY LockedList)
{
    PUSBPORT_ENDPOINT Endpoint;
    PLIST_ENTRY Entry;

    InitializeListHead(LockedList);

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->EndpointListSpinLock);

    for (Entry = FdoExtension->EndpointList.Flink; Entry != &FdoExtension->EndpointList; Entry = Entry->Flink)
    {
        Endpoint = CONTAINING_RECORD(Entry, USBPORT_ENDPOINT, EndpointLink);

        if ((Endpoint->Flags & ENDPOINT_FLAG_ROOTHUB_EP0) || USBPORT_GetEndpointState(Endpoint) != USBPORT_ENDPOINT_ACTIVE)
            continue;

        if (InterlockedIncrement(&Endpoint->LockCounter) != 0)
        {
            USBPORT_ReleaseEndpointLock(Endpoint);
            continue;
        }

        InterlockedIncrement(&Endpoint->TimeoutPin);
        InsertTailList(LockedList, &Endpoint->DispatchLink);

        if (Endpoint->WorkerLink.Flink)
        {
            RemoveEntryList(&Endpoint->WorkerLink);
            Endpoint->WorkerLink.Flink = NULL;
            Endpoint->WorkerLink.Blink = NULL;
        }
    }

    KeReleaseSpinLockFromDpcLevel(&FdoExtension->EndpointListSpinLock);
}

VOID
NTAPI
USBPORT_DpcHandler(
    _In_ PDEVICE_OBJECT FdoDevice)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    PUSBPORT_ENDPOINT Endpoint;
    LIST_ENTRY LockedList;
    BOOLEAN HasWork;

    USBPORT_FlushDoneTransfers(FdoDevice);

    USBPORT_LockActiveEndpoints(FdoExtension, &LockedList);

    while (!IsListEmpty(&LockedList))
    {
        Endpoint = CONTAINING_RECORD(RemoveHeadList(&LockedList), USBPORT_ENDPOINT, DispatchLink);
        Endpoint->DispatchLink.Flink = NULL;
        Endpoint->DispatchLink.Blink = NULL;

        USBPORT_EndpointWorker(Endpoint, TRUE);
        USBPORT_FlushPendingTransfers(Endpoint);
        USBPORT_ReleaseEndpointPin(Endpoint);
    }

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->EndpointListSpinLock);
    HasWork = !IsListEmpty(&FdoExtension->WorkerList);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->EndpointListSpinLock);

    if (HasWork)
        USBPORT_SignalWorkerThread(FdoDevice);

    USBPORT_FlushDoneTransfers(FdoDevice);
}

VOID
NTAPI
USBPORT_WorkerRequestDpc(
    _In_ PRKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PDEVICE_OBJECT FdoDevice = DeferredContext;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    if (InterlockedIncrement(&FdoExtension->IsrDpcHandlerCounter) == 0)
        USBPORT_DpcHandler(FdoDevice);
    InterlockedDecrement(&FdoExtension->IsrDpcHandlerCounter);
}

/* The timer of the controller has IsInterrupt FALSE and leaves the visits to the worker thread */
VOID
NTAPI
USBPORT_IsrDpcHandler(
    _In_ PDEVICE_OBJECT FdoDevice,
    _In_ BOOLEAN IsInterrupt)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    if (InterlockedIncrement(&FdoExtension->IsrDpcHandlerCounter) == 0)
    {
        USBPORT_EndStateChanges(FdoDevice, IsInterrupt ? INVALIDATE_ENDPOINT_ONLY : INVALIDATE_ENDPOINT_WORKER_THREAD);
        if (IsInterrupt)
            USBPORT_DpcHandler(FdoDevice);
    }
    else
    {
        USBPORT_QueueIsrDpc(FdoExtension, FALSE);
    }

    InterlockedDecrement(&FdoExtension->IsrDpcHandlerCounter);
}

VOID
NTAPI
USBPORT_IsrDpc(
    _In_ PRKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PDEVICE_OBJECT FdoDevice = DeferredContext;
    PUSBPORT_DEVICE_EXTENSION FdoExtension = FdoDevice->DeviceExtension;
    BOOLEAN IsSoftInterrupt = SystemArgument2 != NULL;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);

    if (IsSoftInterrupt)
        InterlockedExchange(&FdoExtension->IsrDpcCounter, USBPORT_SOFT_INTERRUPT_NONE);

    KeAcquireSpinLockAtDpcLevel(&FdoExtension->MiniportInterruptsSpinLock);
    FdoExtension->MiniPortInterface->Packet.InterruptDpc(FdoExtension->MiniPortExt,
                                                         (FdoExtension->Flags & USBPORT_FLAG_INTERRUPT_ENABLED) != 0);
    KeReleaseSpinLockFromDpcLevel(&FdoExtension->MiniportInterruptsSpinLock);

    if ((FdoExtension->Flags & USBPORT_FLAG_HC_SUSPEND) && (FdoExtension->TimerFlags & USBPORT_TMFLAG_WAKE))
        USBPORT_CompletePdoWaitWake(FdoDevice);
    else
        USBPORT_IsrDpcHandler(FdoDevice, TRUE);

    USBPORT_ReleaseIsrDpcRundown(FdoExtension);
}

BOOLEAN
NTAPI
USBPORT_InterruptService(
    _In_ PKINTERRUPT Interrupt,
    _In_ PVOID ServiceContext)
{
    PUSBPORT_DEVICE_EXTENSION FdoExtension = ((PDEVICE_OBJECT)ServiceContext)->DeviceExtension;
    PUSBPORT_REGISTRATION_PACKET Packet = &FdoExtension->MiniPortInterface->Packet;

    UNREFERENCED_PARAMETER(Interrupt);

    if (!(FdoExtension->Flags & USBPORT_FLAG_INTERRUPT_ENABLED) ||
        !(FdoExtension->MiniPortFlags & USBPORT_MPFLAG_INTERRUPTS_ENABLED) ||
        !Packet->InterruptService(FdoExtension->MiniPortExt))
    {
        return FALSE;
    }

    /*
     * The line stays asserted until the DPC of the miniport has served the controller. A message comes once: with the
     * interrupts disabled, one that is raised before the DPC would be lost.
     */
    if (!FdoExtension->MessageInterruptsEnabled)
        Packet->DisableInterrupts(FdoExtension->MiniPortExt);

    USBPORT_QueueIsrDpc(FdoExtension, FALSE);
    return TRUE;
}

BOOLEAN
NTAPI
USBPORT_MessageInterruptService(
    _In_ PKINTERRUPT Interrupt,
    _In_ PVOID ServiceContext,
    _In_ ULONG MessageId)
{
    UNREFERENCED_PARAMETER(MessageId);

    return USBPORT_InterruptService(Interrupt, ServiceContext);
}
