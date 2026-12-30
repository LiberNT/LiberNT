/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Timers a caller can name, and timers a driver keeps to itself
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

typedef struct _ETIMER
{
    KTIMER KeTimer;
    KAPC TimerApc;
    KDPC TimerDpc;
    LIST_ENTRY ActiveTimerListEntry;
    KSPIN_LOCK Lock;
    LONG Period;
    BOOLEAN ApcAssociated;
    BOOLEAN WakeTimer;
    LIST_ENTRY WakeTimerListEntry;
    ULONG SetSequence;
    ULONG ApcQueuedSequence;
    ULONGLONG ApcQueuedDueTime;
    BOOLEAN HighResolution;
    KI_HIGH_RESOLUTION_DEADLINE HighResolutionDeadline;
} ETIMER, *PETIMER;

/* GLOBALS ********************************************************************/

POBJECT_TYPE ExTimerObjectType = NULL;

GENERIC_MAPPING ExpTimerMapping =
{
    STANDARD_RIGHTS_READ | TIMER_QUERY_STATE,
    STANDARD_RIGHTS_WRITE | TIMER_MODIFY_STATE,
    STANDARD_RIGHTS_EXECUTE | SYNCHRONIZE,
    TIMER_ALL_ACCESS
};

LIST_ENTRY ExpWakeList;
KSPIN_LOCK ExpWakeListLock;
static volatile LONG ExpWakeGeneration;

/* PRIVATE DATA ***************************************************************/

#define EXP_TIMER_TAG 'emiT'

/* FIXME: only three bits of the setting count fit beside the timer pointer, so an expiry eight settings old passes for a periodic setting */
#define EXP_TIMER_ARMING_MASK 0x7

/*
 * A timer a driver allocates for itself. It is not an object anybody can name,
 * so the kernel keeps whatever it needs of its own here.
 */
typedef struct _EX_TIMER
{
    KTIMER KeTimer;
    KDPC Dpc;
    PEXT_CALLBACK Callback;
    PVOID CallbackContext;
    PEXT_DELETE_CALLBACK DeleteCallback;
    PVOID DeleteContext;
    ULONG Attributes;
    KSPIN_LOCK Lock;
    BOOLEAN Disabled;
    BOOLEAN DeleteAfterExpiry;
    BOOLEAN DeleteQueued;
    BOOLEAN ExpiredWhileDisabled;
    BOOLEAN EverSet;
    BOOLEAN MayHaveExpired;
    WORK_QUEUE_ITEM DeleteWorkItem;
    BOOLEAN HighResolutionSet;
    LONGLONG Period;
    ULONGLONG ScheduledTime;
    KI_HIGH_RESOLUTION_DEADLINE Deadline;
} EX_TIMER;

/* PRIVATE FUNCTIONS **********************************************************/

/*
 * A high-resolution timer hands the kernel the moment it is next due, so the
 * clock can come round for it. Called with the timer's lock held.
 */
static
VOID
ExpArmHighResolutionTimer(
    _Inout_ PETIMER Timer,
    _In_ BOOLEAN Arm)
{
    if (!Timer->HighResolution)
        return;

    if (Arm && Timer->KeTimer.Header.Inserted)
        KiArmHighResolutionDeadline(&Timer->HighResolutionDeadline, Timer->KeTimer.DueTime.QuadPart);
    else
        KiDisarmHighResolutionDeadline(&Timer->HighResolutionDeadline);
}

/* Called with the timer's lock held; the thread's own lock guards the list of timers it set */
static
VOID
ExpUnlinkThreadTimer(
    _Inout_ PETIMER Timer)
{
    PETHREAD Thread = CONTAINING_RECORD(Timer->TimerApc.Thread, ETHREAD, Tcb);

    KeAcquireSpinLockAtDpcLevel(&Thread->ActiveTimerListLock);

    if (Timer->ActiveTimerListEntry.Flink != NULL)
    {
        RemoveEntryList(&Timer->ActiveTimerListEntry);
        Timer->ActiveTimerListEntry.Flink = NULL;
    }

    KeReleaseSpinLockFromDpcLevel(&Thread->ActiveTimerListLock);
}

static
VOID
ExpQueueTimerApc(
    _Inout_ PETIMER Timer,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    ASSERT(Timer->ApcAssociated);

    ObReferenceObject(Timer);

    if (KeInsertQueueApc(&Timer->TimerApc,
                         SystemArgument1,
                         SystemArgument2,
                         IO_NO_INCREMENT))
    {
        Timer->ApcQueuedSequence = Timer->SetSequence;
        return;
    }

    ObDereferenceObject(Timer);
}

static
PVOID
ExpTimerDpcContext(
    _In_ PETIMER Timer)
{
    ASSERT(((ULONG_PTR)Timer & EXP_TIMER_ARMING_MASK) == 0);

    return (PVOID)((ULONG_PTR)Timer | (Timer->SetSequence & EXP_TIMER_ARMING_MASK));
}

/*
 * Runs when a named timer goes off. The timer only tells the thread that set it,
 * through the routine the thread asked for, and only while that request stands.
 */
VOID
NTAPI
ExpTimerDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PETIMER Timer = (PETIMER)((ULONG_PTR)DeferredContext & ~(ULONG_PTR)EXP_TIMER_ARMING_MASK);
    ULONG Arming = (ULONG)((ULONG_PTR)DeferredContext & EXP_TIMER_ARMING_MASK);

    UNREFERENCED_PARAMETER(Dpc);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    KeAcquireSpinLockAtDpcLevel(&Timer->Lock);

    /* An expiry captured before the timer was set again, or while a one-shot setting is still armed, is an earlier arming's */
    if ((Arming != (Timer->SetSequence & EXP_TIMER_ARMING_MASK)) ||
        ((Timer->Period == 0) && Timer->KeTimer.Header.Inserted))
    {
        KeReleaseSpinLockFromDpcLevel(&Timer->Lock);
        return;
    }

    /* A one-shot timer that went off needs the fine clock no more; a periodic one needs it for its next period */
    ExpArmHighResolutionTimer(Timer, Timer->KeTimer.Header.Inserted);

    if (!Timer->ApcAssociated)
    {
        KeReleaseSpinLockFromDpcLevel(&Timer->Lock);
        return;
    }

    /*
     * The routine runs as an APC in the thread that asked for it. A one-shot
     * timer is done with once the APC has been queued.
     */
    ExpQueueTimerApc(Timer, SystemArgument1, SystemArgument2);

    KeReleaseSpinLockFromDpcLevel(&Timer->Lock);
}

/*
 * Runs in the thread that set the timer, before the thread's own routine. A
 * timer that has been cancelled or set again in the meantime says nothing.
 */
VOID
NTAPI
ExpTimerApcKernelRoutine(
    _In_ PKAPC Apc,
    _Inout_ PKNORMAL_ROUTINE *NormalRoutine,
    _Inout_ PVOID *NormalContext,
    _Inout_ PVOID *SystemArgument1,
    _Inout_ PVOID *SystemArgument2)
{
    PETIMER Timer = CONTAINING_RECORD(Apc, ETIMER, TimerApc);
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(NormalContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    KeAcquireSpinLock(&Timer->Lock, &OldIrql);

    if (!Timer->ApcAssociated ||
        (Timer->ApcQueuedSequence != Timer->SetSequence))
    {
        *NormalRoutine = NULL;
        KeReleaseSpinLock(&Timer->Lock, OldIrql);
        ObDereferenceObject(Timer);
        return;
    }

    /* A timer that does not repeat is finished with its thread now. */
    if (Timer->Period == 0)
    {
        Timer->ApcAssociated = FALSE;

        ExpUnlinkThreadTimer(Timer);

        KeReleaseSpinLock(&Timer->Lock, OldIrql);

        ObDereferenceObjectEx(Timer, 2);
        return;
    }

    KeReleaseSpinLock(&Timer->Lock, OldIrql);
    ObDereferenceObject(Timer);
}

static
VOID
NTAPI
ExpTimerApcRundown(
    _In_ PKAPC Apc)
{
    ObDereferenceObject(CONTAINING_RECORD(Apc, ETIMER, TimerApc));
}

static
BOOLEAN
ExpTimerMayHaveRunDpc(
    _In_ PETIMER Timer)
{
    return Timer->HighResolution || (Timer->TimerApc.KernelRoutine != NULL);
}

/*
 * Takes a timer off whatever it is still listed on when the last handle to it
 * goes away, so nothing is left pointing at it.
 */
VOID
NTAPI
ExpDeleteTimer(
    _In_ PVOID ObjectBody)
{
    PETIMER Timer = ObjectBody;
    KIRQL OldIrql;

    PAGED_CODE();

    ASSERT(!Timer->ApcAssociated);

    KeCancelTimer(&Timer->KeTimer);

    if (ExpTimerMayHaveRunDpc(Timer))
    {
        KeFlushQueuedDpcs();
    }

    KeAcquireSpinLock(&Timer->Lock, &OldIrql);
    ExpArmHighResolutionTimer(Timer, FALSE);
    KeReleaseSpinLock(&Timer->Lock, OldIrql);

    KeAcquireSpinLock(&ExpWakeListLock, &OldIrql);

    if (Timer->WakeTimerListEntry.Flink != NULL)
    {
        RemoveEntryList(&Timer->WakeTimerListEntry);
        Timer->WakeTimerListEntry.Flink = NULL;
        InterlockedIncrement(&ExpWakeGeneration);
    }

    KeReleaseSpinLock(&ExpWakeListLock, OldIrql);
}

static
LONG
ExpCancelTimerApc(
    _Inout_ PETIMER Timer)
{
    LONG References = 1;

    if (!Timer->ApcAssociated)
    {
        return 0;
    }

    Timer->ApcAssociated = FALSE;

    ExpUnlinkThreadTimer(Timer);

    if (KeRemoveQueueApc(&Timer->TimerApc)) References++;

    return References;
}

BOOLEAN
NTAPI
ExQueryWakeTimer(
    _Out_ PULONGLONG Deadline,
    _Out_ PLONG Generation)
{
    PLIST_ENTRY Entry;
    PETIMER Timer;
    KIRQL Irql;
    BOOLEAN Found = FALSE;

    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);
    *Deadline = 0;
    KeRaiseIrql(SYNCH_LEVEL, &Irql);
    KeAcquireSpinLockAtDpcLevel(&ExpWakeListLock);
    for (Entry = ExpWakeList.Flink; Entry != &ExpWakeList; Entry = Entry->Flink)
    {
        Timer = CONTAINING_RECORD(Entry, ETIMER, WakeTimerListEntry);
        ASSERT(Timer->WakeTimer);
        KiAcquireDispatcherObject(&Timer->KeTimer.Header);
        if (Timer->KeTimer.Header.Inserted && (!Found || Timer->KeTimer.DueTime.QuadPart < *Deadline))
        {
            *Deadline = Timer->KeTimer.DueTime.QuadPart;
            Found = TRUE;
        }
        KiReleaseDispatcherObject(&Timer->KeTimer.Header);
    }
    *Generation = ReadAcquire(&ExpWakeGeneration);
    KeReleaseSpinLockFromDpcLevel(&ExpWakeListLock);
    KeLowerIrql(Irql);
    return Found;
}

BOOLEAN
NTAPI
ExWakeTimersChanged(
    _In_ LONG Generation)
{
    return ReadAcquire(&ExpWakeGeneration) != Generation;
}

static
VOID
ExpSetWakeTimer(
    _Inout_ PETIMER Timer,
    _In_ BOOLEAN Wake)
{
    KIRQL OldIrql;

    KeAcquireSpinLock(&ExpWakeListLock, &OldIrql);

    if (Wake && (Timer->WakeTimerListEntry.Flink == NULL))
    {
        InsertTailList(&ExpWakeList, &Timer->WakeTimerListEntry);
    }
    else if (!Wake && (Timer->WakeTimerListEntry.Flink != NULL))
    {
        RemoveEntryList(&Timer->WakeTimerListEntry);
        Timer->WakeTimerListEntry.Flink = NULL;
    }

    if (Wake || Timer->WakeTimer)
        InterlockedIncrement(&ExpWakeGeneration);
    Timer->WakeTimer = Wake;
    ASSERT(!!Wake == (Timer->WakeTimerListEntry.Flink != NULL));

    KeReleaseSpinLock(&ExpWakeListLock, OldIrql);
}

/* PUBLIC FUNCTIONS ***********************************************************/

CODE_SEG("INIT")
BOOLEAN
NTAPI
ExpInitializeTimerImplementation(VOID)
{
    OBJECT_TYPE_INITIALIZER Initializer;
    UNICODE_STRING Name = RTL_CONSTANT_STRING(L"Timer");

    RtlZeroMemory(&Initializer, sizeof(Initializer));

    Initializer.Length = sizeof(Initializer);
    Initializer.InvalidAttributes = OBJ_OPENLINK;
    Initializer.ValidAccessMask = TIMER_ALL_ACCESS;
    Initializer.GenericMapping = ExpTimerMapping;
    Initializer.PoolType = NonPagedPoolNx;
    Initializer.DefaultNonPagedPoolCharge = 0x148;
    Initializer.DeleteProcedure = ExpDeleteTimer;

    InitializeListHead(&ExpWakeList);
    KeInitializeSpinLock(&ExpWakeListLock);

    return NT_SUCCESS(ObCreateObjectType(&Name,
                                         &Initializer,
                                         NULL,
                                         &ExTimerObjectType));
}

/*
 * Stops every timer a thread set before the thread goes away, because the
 * routines it asked for can no longer be run anywhere.
 */
VOID
NTAPI
ExTimerRundown(VOID)
{
    PETHREAD Thread = PsGetCurrentThread();
    PETIMER Timer;
    KIRQL OldIrql;
    LONG References;

    PAGED_CODE();

    for (;;)
    {
        KeAcquireSpinLock(&Thread->ActiveTimerListLock, &OldIrql);

        if (IsListEmpty(&Thread->ActiveTimerListHead))
        {
            KeReleaseSpinLock(&Thread->ActiveTimerListLock, OldIrql);
            return;
        }

        /* The listing holds a reference, so the timer is alive until the timer lock settles who drops it */
        Timer = CONTAINING_RECORD(Thread->ActiveTimerListHead.Flink, ETIMER, ActiveTimerListEntry);
        ObReferenceObject(Timer);

        KeReleaseSpinLock(&Thread->ActiveTimerListLock, OldIrql);

        KeAcquireSpinLock(&Timer->Lock, &OldIrql);

        References = 0;
        if (Timer->ApcAssociated && (Timer->TimerApc.Thread == &Thread->Tcb))
        {
            References = ExpCancelTimerApc(Timer);
            KeCancelTimer(&Timer->KeTimer);
            ExpArmHighResolutionTimer(Timer, FALSE);
            ExpSetWakeTimer(Timer, FALSE);
        }

        KeReleaseSpinLock(&Timer->Lock, OldIrql);

        ObDereferenceObjectEx(Timer, References + 1);
    }
}

static
NTSTATUS
ExpCreateTimer(
    _Out_ PHANDLE TimerHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ TIMER_TYPE TimerType,
    _In_ BOOLEAN HighResolution)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PETIMER Timer;
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    if ((TimerType != NotificationTimer) &&
        (TimerType != SynchronizationTimer))
    {
        return STATUS_INVALID_PARAMETER_4;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(TimerHandle);
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObCreateObject(PreviousMode,
                            ExTimerObjectType,
                            ObjectAttributes,
                            PreviousMode,
                            NULL,
                            sizeof(ETIMER),
                            0,
                            0,
                            (PVOID *)&Timer);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlZeroMemory(Timer, sizeof(ETIMER));

    KeInitializeTimerEx(&Timer->KeTimer, TimerType);
    KeInitializeDpc(&Timer->TimerDpc, ExpTimerDpcRoutine, ExpTimerDpcContext(Timer));
    KeInitializeSpinLock(&Timer->Lock);
    Timer->HighResolution = HighResolution;

    Status = ObInsertObject(Timer, NULL, DesiredAccess, 0, NULL, &Handle);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *TimerHandle = Handle;
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        return Status;
    }

    *TimerHandle = Handle;
    return Status;
}

NTSTATUS
NTAPI
NtCreateTimer(
    _Out_ PHANDLE TimerHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ TIMER_TYPE TimerType)
{
    return ExpCreateTimer(TimerHandle, DesiredAccess, ObjectAttributes, TimerType, FALSE);
}

NTSTATUS
NTAPI
NtCreateTimer2(
    _Out_ PHANDLE TimerHandle,
    _In_opt_ PVOID Reserved1,
    _In_opt_ POBJECT_ATTRIBUTES ObjectAttributes,
    _In_ ULONG Attributes,
    _In_ ACCESS_MASK DesiredAccess)
{
    UNREFERENCED_PARAMETER(Reserved1);

    /*
     * The attributes are the ones a driver's own timer takes: the kind of timer
     * to make, and whether it keeps the clock at its finest step while set.
     */
    if (Attributes & ~(ULONG)(EX_TIMER_NOTIFICATION | EX_TIMER_HIGH_RESOLUTION))
    {
        return STATUS_INVALID_PARAMETER_4;
    }

    /* A timer made here is never named and takes no object attributes */
    if (ObjectAttributes != NULL)
    {
        return STATUS_INVALID_PARAMETER_3;
    }

    return ExpCreateTimer(TimerHandle,
                          DesiredAccess,
                          NULL,
                          (Attributes & EX_TIMER_NOTIFICATION) ?
                          NotificationTimer : SynchronizationTimer,
                          (Attributes & EX_TIMER_HIGH_RESOLUTION) != 0);
}

NTSTATUS
NTAPI
NtOpenTimer(
    _Out_ PHANDLE TimerHandle,
    _In_ ACCESS_MASK DesiredAccess,
    _In_ POBJECT_ATTRIBUTES ObjectAttributes)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    HANDLE Handle;
    NTSTATUS Status;

    PAGED_CODE();

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteHandle(TimerHandle);
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObOpenObjectByName(ObjectAttributes,
                                ExTimerObjectType,
                                PreviousMode,
                                NULL,
                                DesiredAccess,
                                NULL,
                                &Handle);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *TimerHandle = Handle;
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        return Status;
    }

    *TimerHandle = Handle;
    return Status;
}

static
NTSTATUS
ExpSetTimer(
    _In_ HANDLE TimerHandle,
    _In_ LARGE_INTEGER SafeDueTime,
    _In_opt_ PTIMER_APC_ROUTINE TimerApcRoutine,
    _In_opt_ PVOID TimerContext,
    _In_ BOOLEAN WakeTimer,
    _In_ LONG Period,
    _Out_ PBOOLEAN PreviousState,
    _In_ KPROCESSOR_MODE PreviousMode)
{
    PETHREAD Thread = PsGetCurrentThread();
    PETIMER Timer;
    ULONGLONG Now;
    BOOLEAN State, Requested = WakeTimer;
    LONG References;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();
    ASSERT(Period >= 0);

    WakeTimer = Requested && PopWakeTimerSupported();

    Status = ObReferenceObjectByHandle(TimerHandle,
                                       TIMER_MODIFY_STATE,
                                       ExTimerObjectType,
                                       PreviousMode,
                                       (PVOID *)&Timer,
                                       NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    KeAcquireSpinLock(&Timer->Lock, &OldIrql);

    /* Whatever the timer was told to do before is forgotten. */
    References = ExpCancelTimerApc(Timer);

    State = KeReadStateTimer(&Timer->KeTimer);
    KeCancelTimer(&Timer->KeTimer);
    KeRemoveQueueDpc(&Timer->TimerDpc);

    Timer->SetSequence++;
    KeInitializeDpc(&Timer->TimerDpc, ExpTimerDpcRoutine, ExpTimerDpcContext(Timer));
    Timer->Period = Period;

    if (TimerApcRoutine != NULL)
    {
        KeInitializeApc(&Timer->TimerApc,
                        &Thread->Tcb,
                        CurrentApcEnvironment,
                        ExpTimerApcKernelRoutine,
                        ExpTimerApcRundown,
                        (PKNORMAL_ROUTINE)TimerApcRoutine,
                        PreviousMode,
                        TimerContext);

        Timer->ApcAssociated = TRUE;

        ObReferenceObject(Timer);

        KeAcquireSpinLockAtDpcLevel(&Thread->ActiveTimerListLock);
        InsertTailList(&Thread->ActiveTimerListHead,
                       &Timer->ActiveTimerListEntry);
        KeReleaseSpinLockFromDpcLevel(&Thread->ActiveTimerListLock);
    }

    /* A process that asked for no timer resolution gets its timer on the default tick (timeBeginPeriod, Windows 10 2004) */
    if ((PreviousMode != KernelMode) && !Timer->HighResolution && (SafeDueTime.QuadPart < 0) &&
        !PsGetCurrentProcess()->SetTimerResolution)
    {
        /* FIXME: the later periods of a periodic timer are not moved to the default tick */
        Now = KiQueryInterruptTimePrecise(NULL, FALSE);
        SafeDueTime.QuadPart = -(LONGLONG)(KiRoundToDefaultTimerResolution(Now - SafeDueTime.QuadPart) - Now);
    }

    KeSetTimerEx(&Timer->KeTimer,
                 SafeDueTime,
                 Period,
                 ((TimerApcRoutine != NULL) || Timer->HighResolution) ? &Timer->TimerDpc : NULL);
    ExpArmHighResolutionTimer(Timer, TRUE);
    ExpSetWakeTimer(Timer, WakeTimer);

    KeReleaseSpinLock(&Timer->Lock, OldIrql);

    ObDereferenceObjectEx(Timer, References + 1);

    *PreviousState = State;
    return Requested && !WakeTimer ? STATUS_TIMER_RESUME_IGNORED : STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtSetTimer(
    _In_ HANDLE TimerHandle,
    _In_ PLARGE_INTEGER DueTime,
    _In_opt_ PTIMER_APC_ROUTINE TimerApcRoutine,
    _In_opt_ PVOID TimerContext,
    _In_ BOOLEAN WakeTimer,
    _In_opt_ LONG Period,
    _Out_opt_ PBOOLEAN PreviousState)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    LARGE_INTEGER SafeDueTime;
    BOOLEAN State;
    NTSTATUS Status;

    PAGED_CODE();

    if (Period < 0)
    {
        return STATUS_INVALID_PARAMETER_6;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForReadLargeInteger(DueTime);
            SafeDueTime = *DueTime;
            if (PreviousState != NULL) ProbeForWriteBoolean(PreviousState);
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        SafeDueTime = *DueTime;
    }

    Status = ExpSetTimer(TimerHandle,
                         SafeDueTime,
                         TimerApcRoutine,
                         TimerContext,
                         WakeTimer,
                         Period,
                         &State,
                         PreviousMode);
    if (!NT_SUCCESS(Status) || PreviousState == NULL)
    {
        return Status;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *PreviousState = State;
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        return Status;
    }

    *PreviousState = State;
    return Status;
}

NTSTATUS
NTAPI
NtSetTimerEx(
    _In_ HANDLE TimerHandle,
    _In_ TIMER_SET_INFORMATION_CLASS TimerSetInformationClass,
    _Inout_updates_bytes_opt_(TimerSetInformationLength) PVOID TimerSetInformation,
    _In_ ULONG TimerSetInformationLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    TIMER_SET_COALESCABLE_TIMER_INFO Info;
    BOOLEAN State;
    NTSTATUS Status;

    PAGED_CODE();

    if (TimerSetInformationClass != TimerSetCoalescableTimer)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (TimerSetInformationLength != sizeof(Info))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForRead(TimerSetInformation, sizeof(Info), sizeof(ULONG));
            Info = *(PTIMER_SET_COALESCABLE_TIMER_INFO)TimerSetInformation;
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }
    else
    {
        ASSERT(TimerSetInformation != NULL);
        Info = *(PTIMER_SET_COALESCABLE_TIMER_INFO)TimerSetInformation;
    }

    if (Info.Period > MAXLONG)
    {
        return STATUS_INVALID_PARAMETER_3;
    }

    /* TODO: TolerableDelay does not let the timer be coalesced, and the wake reason is not recorded */
    Status = ExpSetTimer(TimerHandle,
                         Info.DueTime,
                         Info.TimerApcRoutine,
                         Info.TimerContext,
                         Info.WakeContext != NULL,
                         (LONG)Info.Period,
                         &State,
                         PreviousMode);
    if (!NT_SUCCESS(Status) || Info.PreviousState == NULL)
    {
        return Status;
    }

    /* A previous state the caller cannot receive does not undo the timer it set */
    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWriteBoolean(Info.PreviousState);
            *Info.PreviousState = State;
        }
        _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
        {
            NOTHING;
        }
        _SEH2_END;
        return Status;
    }

    *Info.PreviousState = State;
    return Status;
}

NTSTATUS
NTAPI
NtCancelTimer(
    _In_ HANDLE TimerHandle,
    _Out_opt_ PBOOLEAN CurrentState)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PETIMER Timer;
    BOOLEAN State;
    LONG References;
    KIRQL OldIrql;
    NTSTATUS Status;

    PAGED_CODE();

    if ((CurrentState != NULL) && (PreviousMode != KernelMode))
    {
        _SEH2_TRY
        {
            ProbeForWriteBoolean(CurrentState);
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObReferenceObjectByHandle(TimerHandle,
                                       TIMER_MODIFY_STATE,
                                       ExTimerObjectType,
                                       PreviousMode,
                                       (PVOID *)&Timer,
                                       NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    KeAcquireSpinLock(&Timer->Lock, &OldIrql);

    References = ExpCancelTimerApc(Timer);

    KeCancelTimer(&Timer->KeTimer);
    State = KeReadStateTimer(&Timer->KeTimer);
    ExpArmHighResolutionTimer(Timer, FALSE);
    ExpSetWakeTimer(Timer, FALSE);

    KeReleaseSpinLock(&Timer->Lock, OldIrql);

    ObDereferenceObjectEx(Timer, References + 1);

    if (CurrentState == NULL)
    {
        return STATUS_SUCCESS;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            *CurrentState = State;
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            Status = _SEH2_GetExceptionCode();
        }
        _SEH2_END;

        return Status;
    }

    *CurrentState = State;
    return STATUS_SUCCESS;
}

NTSTATUS
NTAPI
NtQueryTimer(
    _In_ HANDLE TimerHandle,
    _In_ TIMER_INFORMATION_CLASS TimerInformationClass,
    _Out_ PVOID TimerInformation,
    _In_ ULONG TimerInformationLength,
    _Out_opt_ PULONG ReturnLength)
{
    KPROCESSOR_MODE PreviousMode = ExGetPreviousMode();
    PETIMER Timer;
    TIMER_BASIC_INFORMATION Basic;
    KIRQL Irql;
    NTSTATUS Status;

    PAGED_CODE();

    if (TimerInformationClass != TimerBasicInformation)
    {
        return STATUS_INVALID_INFO_CLASS;
    }

    if (TimerInformationLength < sizeof(TIMER_BASIC_INFORMATION))
    {
        return STATUS_INFO_LENGTH_MISMATCH;
    }

    if (PreviousMode != KernelMode)
    {
        _SEH2_TRY
        {
            ProbeForWrite(TimerInformation,
                          sizeof(TIMER_BASIC_INFORMATION),
                          sizeof(ULONG));
            if (ReturnLength != NULL) ProbeForWriteUlong(ReturnLength);
        }
        _SEH2_EXCEPT(ExSystemExceptionFilter())
        {
            _SEH2_YIELD(return _SEH2_GetExceptionCode());
        }
        _SEH2_END;
    }

    Status = ObReferenceObjectByHandle(TimerHandle,
                                       TIMER_QUERY_STATE,
                                       ExTimerObjectType,
                                       PreviousMode,
                                       (PVOID *)&Timer,
                                       NULL);
    if (!NT_SUCCESS(Status))
    {
        return Status;
    }

    RtlZeroMemory(&Basic, sizeof(Basic));
    KeRaiseIrql(SYNCH_LEVEL, &Irql);
    KiAcquireDispatcherObject(&Timer->KeTimer.Header);
    Basic.SignalState = Timer->KeTimer.Header.SignalState != 0;
    if (Timer->KeTimer.Header.Inserted)
        Basic.TimeRemaining.QuadPart = (LONGLONG)(Timer->KeTimer.DueTime.QuadPart - KeQueryInterruptTime());
    KiReleaseDispatcherObject(&Timer->KeTimer.Header);
    KeLowerIrql(Irql);

    ObDereferenceObject(Timer);

    _SEH2_TRY
    {
        *(PTIMER_BASIC_INFORMATION)TimerInformation = Basic;
        if (ReturnLength != NULL)
        {
            *ReturnLength = sizeof(TIMER_BASIC_INFORMATION);
        }
    }
    _SEH2_EXCEPT(ExSystemExceptionFilter())
    {
        Status = _SEH2_GetExceptionCode();
    }
    _SEH2_END;

    return Status;
}

/* TIMERS A DRIVER KEEPS TO ITSELF ********************************************/

/*
 * A high-resolution timer is due again a whole period, in hundreds of
 * nanoseconds, after the moment it was last due; periods that went by while the
 * system was busy are skipped rather than delivered late. Called with the
 * timer's lock held.
 */
static
VOID
ExpRearmHighResolutionTimer(
    _Inout_ PEX_TIMER Timer)
{
    LARGE_INTEGER Due;
    ULONGLONG Now;

    ASSERT(Timer->Period > 0);

    Now = KiQueryInterruptTimePrecise(NULL, FALSE);
    Timer->ScheduledTime += (ULONGLONG)Timer->Period;
    if (Timer->ScheduledTime <= Now)
    {
        Timer->ScheduledTime += ((Now - Timer->ScheduledTime) / (ULONGLONG)Timer->Period + 1) *
                                (ULONGLONG)Timer->Period;
    }

    Due.QuadPart = -(LONGLONG)(Timer->ScheduledTime - Now);
    KeSetTimerEx(&Timer->KeTimer, Due, 0, &Timer->Dpc);
    KiArmHighResolutionDeadline(&Timer->Deadline, Timer->KeTimer.DueTime.QuadPart);
}

/*
 * A setting that replaced a pending one left nothing behind; any other may
 * have gone off, so its callback can still be queued or running. Called with
 * the timer's lock held.
 */
static
VOID
ExpNoteTimerSetting(
    _Inout_ PEX_TIMER Timer,
    _In_ BOOLEAN ReplacedPending,
    _In_ LONGLONG Period)
{
    if (Period != 0 || (Timer->EverSet && !ReplacedPending))
        Timer->MayHaveExpired = TRUE;
    Timer->EverSet = TRUE;
}

/* The object goes first, then the driver hears about it (WDK, ExTimerDeleteCallback) */
static
VOID
ExpFinishTimerDelete(
    _In_ PEX_TIMER Timer)
{
    PEXT_DELETE_CALLBACK DeleteCallback = Timer->DeleteCallback;
    PVOID DeleteContext = Timer->DeleteContext;

    ASSERT(Timer->Disabled);
    ASSERT(!Timer->KeTimer.Header.Inserted && !Timer->Deadline.Armed);

    ExFreePoolWithTag(Timer, EXP_TIMER_TAG);

    if (DeleteCallback != NULL)
        DeleteCallback(DeleteContext);
}

static
VOID
NTAPI
ExpDeleteTimerWorker(
    _In_ PVOID Context)
{
    PEX_TIMER Timer = Context;

    ASSERT(Timer->Disabled && Timer->DeleteQueued);
    ASSERT(KeGetCurrentIrql() == PASSIVE_LEVEL);

    /* Taking the timer table's lock puts an expiry the clock is still handing out ahead of the flush */
    KeCancelTimer(&Timer->KeTimer);

    /* An expiry already under way, or the callback that asked for the deletion, finishes first */
    KeFlushQueuedDpcs();
    ExpFinishTimerDelete(Timer);
}

static
VOID
ExpQueueTimerDelete(
    _In_ PEX_TIMER Timer)
{
    ExInitializeWorkItem(&Timer->DeleteWorkItem, ExpDeleteTimerWorker, Timer);
    ExQueueWorkItem(&Timer->DeleteWorkItem, DelayedWorkQueue);
}

static
VOID
NTAPI
ExpExTimerDpcRoutine(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PEX_TIMER Timer = DeferredContext;
    BOOLEAN Call = TRUE;
    BOOLEAN Delete = FALSE;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);

    KeAcquireSpinLockAtDpcLevel(&Timer->Lock);

    /* A timer that was being deleted goes off at most once more (WDK, Deleting a System-Allocated Timer Object) */
    if (Timer->Disabled)
    {
        /* A one-shot timer still on the table was set again after the expiry this routine is for */
        if ((Timer->KeTimer.Period != 0) || !Timer->KeTimer.Header.Inserted)
        {
            Call = !Timer->ExpiredWhileDisabled;
            Timer->ExpiredWhileDisabled = TRUE;
        }
    }
    else if ((Timer->Attributes & EX_TIMER_HIGH_RESOLUTION) &&
             Timer->HighResolutionSet && !Timer->KeTimer.Header.Inserted)
    {
        /* A timer set again since it went off keeps the setting it was given */
        if (Timer->Period != 0)
        {
            ExpRearmHighResolutionTimer(Timer);
        }
        else
        {
            Timer->HighResolutionSet = FALSE;
            KiDisarmHighResolutionDeadline(&Timer->Deadline);
        }
    }

    KeReleaseSpinLockFromDpcLevel(&Timer->Lock);

    if (Call && Timer->Callback != NULL)
    {
        Timer->Callback((PEX_TIMER)Timer, Timer->CallbackContext);
    }

    KeAcquireSpinLockAtDpcLevel(&Timer->Lock);
    if (Timer->ExpiredWhileDisabled && Timer->DeleteAfterExpiry && !Timer->DeleteQueued)
    {
        KeCancelTimer(&Timer->KeTimer);
        KiDisarmHighResolutionDeadline(&Timer->Deadline);
        Timer->DeleteQueued = TRUE;
        Delete = TRUE;
    }
    KeReleaseSpinLockFromDpcLevel(&Timer->Lock);

    if (Delete)
        ExpQueueTimerDelete(Timer);
}

PEX_TIMER
NTAPI
ExAllocateTimer(
    _In_opt_ PEXT_CALLBACK Callback,
    _In_opt_ PVOID CallbackContext,
    _In_ ULONG Attributes)
{
    PEX_TIMER Timer;

    Timer = ExAllocatePoolZero(NonPagedPool,
                               sizeof(EX_TIMER),
                               EXP_TIMER_TAG);
    if (Timer == NULL)
    {
        return NULL;
    }

    Timer->Callback = Callback;
    Timer->CallbackContext = CallbackContext;
    Timer->Attributes = Attributes;
    KeInitializeSpinLock(&Timer->Lock);

    KeInitializeTimerEx(&Timer->KeTimer,
                        (Attributes & EX_TIMER_NOTIFICATION) ?
                        NotificationTimer : SynchronizationTimer);
    KeInitializeDpc(&Timer->Dpc, ExpExTimerDpcRoutine, Timer);

    return Timer;
}

BOOLEAN
NTAPI
ExSetTimer(
    _In_ PEX_TIMER Timer,
    _In_ LONGLONG DueTime,
    _In_ LONGLONG Period,
    _In_opt_ PEXT_SET_PARAMETERS Parameters)
{
    LARGE_INTEGER Due;
    LONG Interval;
    BOOLEAN WasSet;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Parameters);

    Due.QuadPart = DueTime;

    KeAcquireSpinLock(&Timer->Lock, &OldIrql);

    /* A timer being deleted takes no more settings (WDK, Deleting a System-Allocated Timer Object) */
    if (Timer->Disabled)
    {
        KeReleaseSpinLock(&Timer->Lock, OldIrql);
        return FALSE;
    }

    /* The period of a high-resolution timer is kept to the hundred nanoseconds it is given in (WDK, High-resolution timers) */
    if (Timer->Attributes & EX_TIMER_HIGH_RESOLUTION)
    {
        WasSet = KeSetTimerEx(&Timer->KeTimer, Due, 0, &Timer->Dpc);
        ExpNoteTimerSetting(Timer, WasSet, Period);
        Timer->Period = Period;
        Timer->ScheduledTime = Timer->KeTimer.DueTime.QuadPart;
        Timer->HighResolutionSet = TRUE;
        if (Timer->KeTimer.Header.Inserted)
            KiArmHighResolutionDeadline(&Timer->Deadline, Timer->ScheduledTime);

        KeReleaseSpinLock(&Timer->Lock, OldIrql);
        return WasSet;
    }

    /*
     * The period is given in the same units as the due time, but the kernel's
     * own timers count their period in milliseconds.
     */
    Interval = (LONG)(Period / 10000);

    WasSet = KeSetTimerEx(&Timer->KeTimer, Due, Interval, &Timer->Dpc);
    ExpNoteTimerSetting(Timer, WasSet, Period);

    KeReleaseSpinLock(&Timer->Lock, OldIrql);
    return WasSet;
}

BOOLEAN
NTAPI
ExCancelTimer(
    _Inout_ PEX_TIMER Timer,
    _In_opt_ PEXT_CANCEL_PARAMETERS Parameters)
{
    BOOLEAN WasSet;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Parameters);

    KeAcquireSpinLock(&Timer->Lock, &OldIrql);

    if (Timer->Disabled)
    {
        KeReleaseSpinLock(&Timer->Lock, OldIrql);
        return FALSE;
    }

    WasSet = KeCancelTimer(&Timer->KeTimer);
    if (Timer->Attributes & EX_TIMER_HIGH_RESOLUTION)
    {
        Timer->HighResolutionSet = FALSE;
        KiDisarmHighResolutionDeadline(&Timer->Deadline);
    }

    KeReleaseSpinLock(&Timer->Lock, OldIrql);
    return WasSet;
}

/* A timer still set goes off first unless cancelled; without Wait a worker frees it once no routine can run */
BOOLEAN
NTAPI
ExDeleteTimer(
    _In_ PEX_TIMER Timer,
    _In_ BOOLEAN Cancel,
    _In_ BOOLEAN Wait,
    _In_opt_ PEXT_DELETE_PARAMETERS Parameters)
{
    BOOLEAN WasSet = FALSE;
    BOOLEAN CallbackPossible;
    KIRQL OldIrql;

    ASSERT(KeGetCurrentIrql() <= (Wait ? APC_LEVEL : DISPATCH_LEVEL));
    ASSERT(Cancel || !Wait);

    /* FIXME: Windows stops the machine when Wait comes without Cancel; the stop code is not documented, so the timer is cancelled instead */
    if (Wait)
        Cancel = TRUE;

    KeAcquireSpinLock(&Timer->Lock, &OldIrql);

    if (Timer->Disabled)
    {
        KeReleaseSpinLock(&Timer->Lock, OldIrql);
        return FALSE;
    }

    Timer->Disabled = TRUE;
    if (Parameters != NULL)
    {
        Timer->DeleteCallback = Parameters->DeleteCallback;
        Timer->DeleteContext = Parameters->DeleteContext;
    }

    if (Cancel)
        WasSet = KeCancelTimer(&Timer->KeTimer);

    /* A periodic timer is off the table for a moment each time the clock puts it back */
    if (Timer->KeTimer.Header.Inserted || (Timer->KeTimer.Period != 0))
    {
        Timer->DeleteAfterExpiry = TRUE;
        KeReleaseSpinLock(&Timer->Lock, OldIrql);
        return FALSE;
    }

    Timer->HighResolutionSet = FALSE;
    KiDisarmHighResolutionDeadline(&Timer->Deadline);
    Timer->DeleteQueued = !Wait;
    CallbackPossible = Timer->EverSet && (!WasSet || Timer->MayHaveExpired);

    KeReleaseSpinLock(&Timer->Lock, OldIrql);

    if (!Wait)
    {
        ExpQueueTimerDelete(Timer);
        return WasSet;
    }

    /* A timer taken off the table before any of its settings went off never queued its DPC */
    if (CallbackPossible)
        KeFlushQueuedDpcs();
    ExpFinishTimerDelete(Timer);
    return WasSet;
}

/* EOF */
