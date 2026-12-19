/*
 * PROJECT:     LiberNT Kernel Streaming
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Default clock
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "ksp.h"

#define KSP_CLOCK_TAG 'lCsK'

static KDEFERRED_ROUTINE KspClockDpc;

static
PKSIDEFAULTCLOCK
KspClockFromFile(
    _In_ PFILE_OBJECT FileObject)
{
    PKSCLOCKINSTANCE Instance = FileObject->FsContext;

    ASSERT(Instance != NULL);
    ASSERT(Instance->DefaultClock->ReferenceCount > 0);
    return Instance->DefaultClock;
}

PKSIDEFAULTCLOCK
KspReferenceClock(
    _In_ PKSIDEFAULTCLOCK Clock)
{
    LONG Count = InterlockedIncrement(&Clock->ReferenceCount);

    ASSERT(Count > 1);
    DBG_UNREFERENCED_LOCAL_VARIABLE(Count);
    return Clock;
}

VOID
KspReleaseClock(
    _In_ PKSIDEFAULTCLOCK Clock)
{
    LONG Count = InterlockedDecrement(&Clock->ReferenceCount);

    ASSERT(Count >= 0);
    if (Count == 0)
    {
        ASSERT(IsListEmpty(&Clock->EventQueue));
        ExFreePoolWithTag(Clock, KSP_CLOCK_TAG);
    }
}

static
LONGLONG
KspPhysicalTime(
    _In_ PKSIDEFAULTCLOCK Clock)
{
    LARGE_INTEGER Counter = KeQueryPerformanceCounter(NULL);

    return KSCONVERT_PERFORMANCE_TIME(Clock->Frequency, Counter);
}

/* The owner's time function can be called until the owner frees the clock, and the owner waits for the last call */
static
BOOLEAN
KspAcquireExternalTime(
    _In_ PKSIDEFAULTCLOCK Clock)
{
    LONG Count = ReadNoFence(&Clock->ExternalTimeReferenceCount), Seen;

    while (Count != 0)
    {
        ASSERT(Count > 0);
        Seen = InterlockedCompareExchange(&Clock->ExternalTimeReferenceCount, Count + 1, Count);
        if (Seen == Count)
            return TRUE;
        Count = Seen;
    }
    return FALSE;
}

static
VOID
KspReleaseExternalTime(
    _In_ PKSIDEFAULTCLOCK Clock)
{
    LONG Count = InterlockedDecrement(&Clock->ExternalTimeReferenceCount);

    ASSERT(Count >= 0);
    if (Count == 0)
        KeSetEvent(&Clock->FreeEvent, IO_NO_INCREMENT, FALSE);
}

LONGLONG
KspClockTime(
    _In_ PKSIDEFAULTCLOCK Clock,
    _Out_ PLONGLONG PhysicalTime)
{
    LONGLONG Time;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= DISPATCH_LEVEL);
    if (Clock->CorrelatedTime != NULL && KspAcquireExternalTime(Clock))
    {
        Time = ((PFNKSCORRELATEDTIME)(PVOID)Clock->CorrelatedTime)(Clock->Context, PhysicalTime);
        KeAcquireSpinLock(&Clock->TimeAccessLock, &OldIrql);
        Clock->LastStreamTime = Time;
        KeReleaseSpinLock(&Clock->TimeAccessLock, OldIrql);
        KspReleaseExternalTime(Clock);
        return Time;
    }

    KeAcquireSpinLock(&Clock->TimeAccessLock, &OldIrql);
    *PhysicalTime = KspPhysicalTime(Clock);
    if (Clock->CorrelatedTime != NULL)
        Time = Clock->LastStreamTime;
    else if (Clock->State == KSSTATE_RUN)
        Time = *PhysicalTime - Clock->RunningTimeDelta;
    else
        Time = Clock->LastRunningTime;
    KeReleaseSpinLock(&Clock->TimeAccessLock, OldIrql);
    return Time;
}

/* The base of an event is the next time it is due, and a mark that has been reached is due no more */
static
PKSINTERVAL
KspEventInterval(
    _In_ PKSEVENT_ENTRY Entry)
{
    return (PKSINTERVAL)(Entry + 1);
}

static
VOID
KspAdvanceEvent(
    _In_ PKSEVENT_ENTRY Entry,
    _In_ LONGLONG Time)
{
    PKSINTERVAL Interval = KspEventInterval(Entry);
    ULONGLONG Step;

    ASSERT(Time >= Interval->TimeBase);
    if (Entry->EventItem->EventId != KSEVENT_CLOCK_INTERVAL_MARK)
    {
        Interval->TimeBase = MAXLONGLONG;
        return;
    }
    ASSERT(Interval->Interval > 0);
    Step = Interval->Interval - ((ULONGLONG)Time - (ULONGLONG)Interval->TimeBase) % Interval->Interval;
    if (Time > 0 && Step > (ULONGLONG)(MAXLONGLONG - Time))
        Interval->TimeBase = MAXLONGLONG;
    else
        Interval->TimeBase = Time + Step;
}

static
VOID
KspSetClockTimer(
    _In_ PKSIDEFAULTCLOCK Clock)
{
    LONGLONG Next = MAXLONGLONG, Time, PhysicalTime;
    LARGE_INTEGER DueTime;
    PKSEVENT_ENTRY Entry;
    PLIST_ENTRY Link;
    BOOLEAN Queued;

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
    if (Clock->State != KSSTATE_RUN)
        return;

    for (Link = Clock->EventQueue.Flink; Link != &Clock->EventQueue; Link = Link->Flink)
    {
        Entry = CONTAINING_RECORD(Link, KSEVENT_ENTRY, ListEntry);
        Next = min(Next, KspEventInterval(Entry)->TimeBase);
    }
    if (Next == MAXLONGLONG)
        return;

    Time = KspClockTime(Clock, &PhysicalTime);
    Clock->LastDueTime = Next;
    DueTime.QuadPart = -1;
    if (Next > Time)
        DueTime.QuadPart = (ULONGLONG)Next - (ULONGLONG)Time > MAXLONGLONG ? -MAXLONGLONG : Time - Next;

    InterlockedIncrement(&Clock->ReferenceCount);
    if (Clock->SetTimer != NULL)
        Queued = Clock->SetTimer(Clock->Context, &Clock->QueueTimer, DueTime, &Clock->QueueDpc);
    else
        Queued = KeSetTimerEx(&Clock->QueueTimer, DueTime, 0, &Clock->QueueDpc);
    if (Queued)
        KspReleaseClock(Clock);
}

static
VOID
KspCancelClockTimer(
    _In_ PKSIDEFAULTCLOCK Clock)
{
    BOOLEAN Queued;

    if (Clock->CancelTimer != NULL)
        Queued = Clock->CancelTimer(Clock->Context, &Clock->QueueTimer);
    else
        Queued = KeCancelTimer(&Clock->QueueTimer);
    if (Queued)
        KspReleaseClock(Clock);
}

static
VOID
NTAPI
KspClockDpc(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PKSIDEFAULTCLOCK Clock = DeferredContext;
    LONGLONG Time, PhysicalTime;
    PKSEVENT_ENTRY Entry;
    PLIST_ENTRY Link;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    KeAcquireSpinLockAtDpcLevel(&Clock->EventQueueLock);
    if (Clock->State == KSSTATE_RUN)
    {
        Time = KspClockTime(Clock, &PhysicalTime);
        Link = Clock->EventQueue.Flink;
        while (Link != &Clock->EventQueue)
        {
            Entry = CONTAINING_RECORD(Link, KSEVENT_ENTRY, ListEntry);
            Link = Link->Flink;
            if (KspEventInterval(Entry)->TimeBase > Time || KspEventInterval(Entry)->TimeBase == MAXLONGLONG)
                continue;
            KspAdvanceEvent(Entry, Time);
            KsGenerateEvent(Entry);
        }
        KspSetClockTimer(Clock);
    }
    KeReleaseSpinLockFromDpcLevel(&Clock->EventQueueLock);
    KspReleaseClock(Clock);
}

NTSTATUS
NTAPI
KsAllocateDefaultClockEx(
    _Out_ PKSDEFAULTCLOCK *DefaultClock,
    _In_opt_ PVOID Context,
    _In_opt_ PFNKSSETTIMER SetTimer,
    _In_opt_ PFNKSCANCELTIMER CancelTimer,
    _In_opt_ PFNKSCORRELATEDTIME CorrelatedTime,
    _In_opt_ const KSRESOLUTION *Resolution,
    _In_ ULONG Flags)
{
    PKSIDEFAULTCLOCK Clock;
    LARGE_INTEGER Frequency;

    PAGED_CODE();
    ASSERT((SetTimer == NULL) == (CancelTimer == NULL));
    ASSERT(Flags == 0);
    DBG_UNREFERENCED_PARAMETER(Flags);

    *DefaultClock = NULL;
    Clock = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Clock), KSP_CLOCK_TAG);
    if (Clock == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;

    RtlZeroMemory(Clock, sizeof(*Clock));
    KeQueryPerformanceCounter(&Frequency);
    Clock->Frequency = Frequency.QuadPart;
    KeInitializeSpinLock(&Clock->TimeAccessLock);
    InitializeListHead(&Clock->EventQueue);
    KeInitializeSpinLock(&Clock->EventQueueLock);
    KeInitializeTimerEx(&Clock->QueueTimer, NotificationTimer);
    KeInitializeDpc(&Clock->QueueDpc, KspClockDpc, Clock);
    KeInitializeEvent(&Clock->FreeEvent, NotificationEvent, FALSE);
    Clock->ReferenceCount = 1;
    Clock->State = KSSTATE_STOP;
    Clock->SetTimer = SetTimer;
    Clock->CancelTimer = CancelTimer;
    Clock->CorrelatedTime = (PFNKSCLOCK_CORRELATEDTIME)(PVOID)CorrelatedTime;
    Clock->Context = Context;
    Clock->ExternalTimeReferenceCount = 1;
    Clock->ExternalTimeValid = CorrelatedTime != NULL;
    Clock->Resolution.Granularity = max((NANOSECONDS + Clock->Frequency - 1) / Clock->Frequency, 1);
    Clock->Resolution.Error = KeQueryTimeIncrement() - Clock->Resolution.Granularity;
    if (Resolution != NULL && CorrelatedTime != NULL)
        Clock->Resolution.Granularity = Resolution->Granularity;
    if (Resolution != NULL && SetTimer != NULL)
        Clock->Resolution.Error = Resolution->Error;

    *DefaultClock = Clock;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsAllocateDefaultClock(
    _Out_ PKSDEFAULTCLOCK *DefaultClock)
{
    return KsAllocateDefaultClockEx(DefaultClock, NULL, NULL, NULL, NULL, NULL, 0);
}

VOID
NTAPI
KsFreeDefaultClock(
    _In_ PKSDEFAULTCLOCK DefaultClock)
{
    PKSIDEFAULTCLOCK Clock = DefaultClock;

    PAGED_CODE();

    KsSetDefaultClockState(Clock, KSSTATE_STOP);
    if (Clock->ExternalTimeValid)
    {
        Clock->ExternalTimeValid = FALSE;
        KspReleaseExternalTime(Clock);
        KeWaitForSingleObject(&Clock->FreeEvent, Executive, KernelMode, FALSE, NULL);
    }
    KspReleaseClock(Clock);
}

KSSTATE
NTAPI
KsGetDefaultClockState(
    _In_ PKSDEFAULTCLOCK DefaultClock)
{
    return ((PKSIDEFAULTCLOCK)DefaultClock)->State;
}

VOID
NTAPI
KsSetDefaultClockState(
    _In_ PKSDEFAULTCLOCK DefaultClock,
    _In_ KSSTATE State)
{
    PKSIDEFAULTCLOCK Clock = DefaultClock;
    LONGLONG PhysicalTime;
    KSSTATE OldState;
    KIRQL OldIrql;

    ASSERT(State >= KSSTATE_STOP);
    ASSERT(State <= KSSTATE_RUN);

    KeAcquireSpinLock(&Clock->EventQueueLock, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&Clock->TimeAccessLock);
    PhysicalTime = KspPhysicalTime(Clock);
    OldState = Clock->State;
    if (State == KSSTATE_RUN && OldState != KSSTATE_RUN)
        Clock->RunningTimeDelta = PhysicalTime - Clock->LastRunningTime;
    else if (State != KSSTATE_RUN && OldState == KSSTATE_RUN)
        Clock->LastRunningTime = PhysicalTime - Clock->RunningTimeDelta;
    Clock->State = State;
    KeReleaseSpinLockFromDpcLevel(&Clock->TimeAccessLock);

    if (State == KSSTATE_RUN)
        KspSetClockTimer(Clock);
    else
        KspCancelClockTimer(Clock);
    KeReleaseSpinLock(&Clock->EventQueueLock, OldIrql);
}

LONGLONG
NTAPI
KsGetDefaultClockTime(
    _In_ PKSDEFAULTCLOCK DefaultClock)
{
    LONGLONG PhysicalTime;

    return KspClockTime(DefaultClock, &PhysicalTime);
}

VOID
NTAPI
KsSetDefaultClockTime(
    _In_ PKSDEFAULTCLOCK DefaultClock,
    _In_ LONGLONG Time)
{
    PKSIDEFAULTCLOCK Clock = DefaultClock;
    KIRQL OldIrql;

    KeAcquireSpinLock(&Clock->EventQueueLock, &OldIrql);
    KeAcquireSpinLockAtDpcLevel(&Clock->TimeAccessLock);
    Clock->LastRunningTime = Time;
    Clock->RunningTimeDelta = KspPhysicalTime(Clock) - Time;
    KeReleaseSpinLockFromDpcLevel(&Clock->TimeAccessLock);
    KspSetClockTimer(Clock);
    KeReleaseSpinLock(&Clock->EventQueueLock, OldIrql);
}

static
LONGLONG
FASTCALL
KspFileGetTime(
    _In_ PFILE_OBJECT FileObject)
{
    return KsGetDefaultClockTime(KspClockFromFile(FileObject));
}

static
LONGLONG
FASTCALL
KspFileGetPhysicalTime(
    _In_ PFILE_OBJECT FileObject)
{
    return KspPhysicalTime(KspClockFromFile(FileObject));
}

static
LONGLONG
FASTCALL
KspFileGetCorrelatedTime(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PLONGLONG SystemTime)
{
    return KspClockTime(KspClockFromFile(FileObject), SystemTime);
}

static
LONGLONG
FASTCALL
KspFileGetCorrelatedPhysicalTime(
    _In_ PFILE_OBJECT FileObject,
    _Out_ PLONGLONG SystemTime)
{
    *SystemTime = KspPhysicalTime(KspClockFromFile(FileObject));
    return *SystemTime;
}

static
PFILE_OBJECT
KspRequestFile(
    _In_ PIRP Irp)
{
    return IoGetCurrentIrpStackLocation(Irp)->FileObject;
}

NTSTATUS
NTAPI
KsiPropertyDefaultClockGetTime(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Out_ PLONGLONG Time)
{
    UNREFERENCED_PARAMETER(Property);

    *Time = KspFileGetTime(KspRequestFile(Irp));
    Irp->IoStatus.Information = sizeof(*Time);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsiPropertyDefaultClockGetPhysicalTime(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Out_ PLONGLONG Time)
{
    UNREFERENCED_PARAMETER(Property);

    *Time = KspFileGetPhysicalTime(KspRequestFile(Irp));
    Irp->IoStatus.Information = sizeof(*Time);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsiPropertyDefaultClockGetCorrelatedTime(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Out_ PKSCORRELATED_TIME Time)
{
    UNREFERENCED_PARAMETER(Property);

    Time->Time = KspFileGetCorrelatedTime(KspRequestFile(Irp), &Time->SystemTime);
    Irp->IoStatus.Information = sizeof(*Time);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsiPropertyDefaultClockGetCorrelatedPhysicalTime(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Out_ PKSCORRELATED_TIME Time)
{
    UNREFERENCED_PARAMETER(Property);

    Time->Time = KspFileGetCorrelatedPhysicalTime(KspRequestFile(Irp), &Time->SystemTime);
    Irp->IoStatus.Information = sizeof(*Time);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsiPropertyDefaultClockGetResolution(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Out_ PKSRESOLUTION Resolution)
{
    UNREFERENCED_PARAMETER(Property);

    *Resolution = KspClockFromFile(KspRequestFile(Irp))->Resolution;
    Irp->IoStatus.Information = sizeof(*Resolution);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsiPropertyDefaultClockGetState(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Out_ PKSSTATE State)
{
    UNREFERENCED_PARAMETER(Property);

    *State = KspClockFromFile(KspRequestFile(Irp))->State;
    Irp->IoStatus.Information = sizeof(*State);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsiPropertyDefaultClockGetFunctionTable(
    _In_ PIRP Irp,
    _In_ PKSPROPERTY Property,
    _Out_ PKSCLOCK_FUNCTIONTABLE FunctionTable)
{
    UNREFERENCED_PARAMETER(Property);

    if (Irp->RequestorMode != KernelMode)
        return STATUS_INVALID_DEVICE_REQUEST;

    FunctionTable->GetTime = KspFileGetTime;
    FunctionTable->GetPhysicalTime = KspFileGetPhysicalTime;
    FunctionTable->GetCorrelatedTime = KspFileGetCorrelatedTime;
    FunctionTable->GetCorrelatedPhysicalTime = KspFileGetCorrelatedPhysicalTime;
    Irp->IoStatus.Information = sizeof(*FunctionTable);
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
KsiDefaultClockAddMarkEvent(
    _In_ PIRP Irp,
    _In_ PKSEVENT_TIME_INTERVAL EventTime,
    _In_ PKSEVENT_ENTRY EventEntry)
{
    PKSIDEFAULTCLOCK Clock = KspClockFromFile(KspRequestFile(Irp));
    PKSINTERVAL Interval = KspEventInterval(EventEntry);
    KIRQL OldIrql;

    ASSERT(EventEntry->EventItem->ExtraEntryData >= sizeof(*Interval));

    Interval->TimeBase = EventTime->TimeBase;
    Interval->Interval = 0;
    if (EventEntry->EventItem->EventId == KSEVENT_CLOCK_INTERVAL_MARK)
    {
        if (EventTime->Interval <= 0)
            return STATUS_INVALID_PARAMETER;
        Interval->Interval = EventTime->Interval;
    }

    KeAcquireSpinLock(&Clock->EventQueueLock, &OldIrql);
    InsertTailList(&Clock->EventQueue, &EventEntry->ListEntry);
    KspSetClockTimer(Clock);
    KeReleaseSpinLock(&Clock->EventQueueLock, OldIrql);
    return STATUS_SUCCESS;
}

static DEFINE_KSPROPERTY_CLOCKSET(KspClockProperties,
                                  KsiPropertyDefaultClockGetTime,
                                  KsiPropertyDefaultClockGetPhysicalTime,
                                  KsiPropertyDefaultClockGetCorrelatedTime,
                                  KsiPropertyDefaultClockGetCorrelatedPhysicalTime,
                                  KsiPropertyDefaultClockGetResolution,
                                  KsiPropertyDefaultClockGetState,
                                  KsiPropertyDefaultClockGetFunctionTable);

static DEFINE_KSPROPERTY_SET_TABLE(KspClockPropertySets)
{
    DEFINE_KSPROPERTY_SET(&KSPROPSETID_Clock, SIZEOF_ARRAY(KspClockProperties), KspClockProperties, 0, NULL)
};

static DEFINE_KSEVENT_TABLE(KspClockEvents)
{
    DEFINE_KSEVENT_ITEM(KSEVENT_CLOCK_INTERVAL_MARK, sizeof(KSEVENT_TIME_INTERVAL), sizeof(KSINTERVAL),
                        (PFNKSADDEVENT)KsiDefaultClockAddMarkEvent, NULL, NULL),
    DEFINE_KSEVENT_ITEM(KSEVENT_CLOCK_POSITION_MARK, sizeof(KSEVENT_TIME_MARK), sizeof(KSINTERVAL),
                        (PFNKSADDEVENT)KsiDefaultClockAddMarkEvent, NULL, NULL)
};

static DEFINE_KSEVENT_SET_TABLE(KspClockEventSets)
{
    DEFINE_KSEVENT_SET(&KSEVENTSETID_Clock, SIZEOF_ARRAY(KspClockEvents), KspClockEvents)
};

static
NTSTATUS
NTAPI
KspClockIoControl(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PKSIDEFAULTCLOCK Clock = KspClockFromFile(KspRequestFile(Irp));
    NTSTATUS Status;

    switch (IoGetCurrentIrpStackLocation(Irp)->Parameters.DeviceIoControl.IoControlCode)
    {
        case IOCTL_KS_PROPERTY:
            Status = KsPropertyHandler(Irp, SIZEOF_ARRAY(KspClockPropertySets), KspClockPropertySets);
            break;
        case IOCTL_KS_ENABLE_EVENT:
            Status = KsEnableEvent(Irp, SIZEOF_ARRAY(KspClockEventSets), KspClockEventSets, NULL, KSEVENTS_NONE, NULL);
            break;
        case IOCTL_KS_DISABLE_EVENT:
            Status = KsDisableEvent(Irp, &Clock->EventQueue, KSEVENTS_SPINLOCK, &Clock->EventQueueLock);
            break;
        default:
            return KsDefaultDeviceIoCompletion(DeviceObject, Irp);
    }
    ASSERT(Status != STATUS_PENDING);
    return KspCompleteIrp(Irp, Status);
}

static
NTSTATUS
NTAPI
KspClockClose(
    _In_ PDEVICE_OBJECT DeviceObject,
    _In_ PIRP Irp)
{
    PFILE_OBJECT FileObject = KspRequestFile(Irp);
    PKSCLOCKINSTANCE Instance = FileObject->FsContext;
    PKSIDEFAULTCLOCK Clock = Instance->DefaultClock;

    UNREFERENCED_PARAMETER(DeviceObject);

    KsFreeEventList(FileObject, &Clock->EventQueue, KSEVENTS_SPINLOCK, &Clock->EventQueueLock);
    KsFreeObjectHeader(Instance->Header);
    ExFreePoolWithTag(Instance, KSP_CLOCK_TAG);
    KspReleaseClock(Clock);
    return KspCompleteIrp(Irp, STATUS_SUCCESS);
}

static const KSDISPATCH_TABLE KspClockDispatch =
{
    KspClockIoControl,
    KsDispatchInvalidDeviceRequest,
    KsDispatchInvalidDeviceRequest,
    KsDispatchInvalidDeviceRequest,
    KspClockClose,
    KsDispatchQuerySecurity,
    KsDispatchSetSecurity,
    KsDispatchFastIoDeviceControlFailure,
    KsDispatchFastReadFailure,
    KsDispatchFastReadFailure
};

NTSTATUS
NTAPI
KsCreateDefaultClock(
    _In_ PIRP Irp,
    _In_ PKSDEFAULTCLOCK DefaultClock)
{
    PKSIDEFAULTCLOCK Clock = DefaultClock;
    PKSCLOCK_CREATE ClockCreate;
    PKSCLOCKINSTANCE Instance;
    NTSTATUS Status;

    PAGED_CODE();

    Status = KsValidateClockCreateRequest(Irp, &ClockCreate);
    if (!NT_SUCCESS(Status))
        return Status;

    Instance = ExAllocatePoolWithTag(NonPagedPoolNx, sizeof(*Instance), KSP_CLOCK_TAG);
    if (Instance == NULL)
        return STATUS_INSUFFICIENT_RESOURCES;
    Instance->DefaultClock = Clock;
    Instance->Reserved = 0;
    Status = KsAllocateObjectHeader(&Instance->Header, 0, NULL, Irp, &KspClockDispatch);
    if (!NT_SUCCESS(Status))
    {
        ExFreePoolWithTag(Instance, KSP_CLOCK_TAG);
        return Status;
    }

    KspReferenceClock(Clock);
    KspRequestFile(Irp)->FsContext = Instance;
    return STATUS_SUCCESS;
}
