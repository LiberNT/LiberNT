/*
 * PROJECT:     LiberNT Kernel
 * LICENSE:     See COPYING in the top-level directory
 * PURPOSE:     Second generation kernel timers
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntoskrnl.h>
#define NDEBUG
#include <debug.h>

/* Layout from the Windows 11 public symbols (_KTIMER2) */
typedef struct _KTIMER2 *PKTIMER2;

typedef
VOID
(NTAPI *PKTIMER2_CALLBACK)(
    _In_ PKTIMER2 Timer,
    _In_opt_ PVOID CallbackContext);

typedef struct _KTIMER2
{
    DISPATCHER_HEADER Header;
    union
    {
        RTL_BALANCED_NODE RbNodes[2];
        LIST_ENTRY ListEntry;
    };
    ULONG64 DueTime[2];
    LONG64 Period;
    PKTIMER2_CALLBACK Callback;
    PVOID CallbackContext;
    PVOID DisableCallback;
    PVOID DisableContext;
    UCHAR AbsoluteSystemTime;
    UCHAR TypeFlags;
    UCHAR CollectionIndex[2];
} KTIMER2;

#ifdef _WIN64
C_ASSERT(FIELD_OFFSET(KTIMER2, RbNodes) == 0x18);
C_ASSERT(FIELD_OFFSET(KTIMER2, DueTime) == 0x48);
C_ASSERT(FIELD_OFFSET(KTIMER2, Period) == 0x58);
C_ASSERT(FIELD_OFFSET(KTIMER2, Callback) == 0x60);
C_ASSERT(FIELD_OFFSET(KTIMER2, CallbackContext) == 0x68);
C_ASSERT(FIELD_OFFSET(KTIMER2, DisableCallback) == 0x70);
C_ASSERT(FIELD_OFFSET(KTIMER2, AbsoluteSystemTime) == 0x80);
C_ASSERT(FIELD_OFFSET(KTIMER2, TypeFlags) == 0x81);
C_ASSERT(FIELD_OFFSET(KTIMER2, CollectionIndex) == 0x82);
C_ASSERT(sizeof(KTIMER2) == 0x88);
#endif

/* The attribute bits ExAllocateTimer documents sit where TypeFlags keeps them */
#define KI_TIMER2_TYPE_FLAGS (EX_TIMER_HIGH_RESOLUTION | EX_TIMER_NO_WAKE)

/* Whether the timer is queued is kept in the dispatcher header's Inserted byte */
#define KiTimer2Inserted(Timer) ((Timer)->Header.Inserted)

static KSPIN_LOCK KiTimer2Lock;
static LIST_ENTRY KiTimer2Queue = { &KiTimer2Queue, &KiTimer2Queue };
static KTIMER KiTimer2Clock;
static KDPC KiTimer2Dpc;
static BOOLEAN KiTimer2ClockReady;

static KDEFERRED_ROUTINE KiTimer2Expire;

static
VOID
KiTimer2ArmClock(VOID)
{
    PKTIMER2 First;
    LARGE_INTEGER Due;
    ULONG64 Now;

    ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

    if (!KiTimer2ClockReady)
    {
        KeInitializeTimer(&KiTimer2Clock);
        KeInitializeDpc(&KiTimer2Dpc, KiTimer2Expire, NULL);
        KiTimer2ClockReady = TRUE;
    }

    if (IsListEmpty(&KiTimer2Queue))
    {
        KeCancelTimer(&KiTimer2Clock);
        return;
    }

    First = CONTAINING_RECORD(KiTimer2Queue.Flink, KTIMER2, ListEntry);
    Now = KeQueryInterruptTime();
    Due.QuadPart = (First->DueTime[0] > Now) ? -(LONG64)(First->DueTime[0] - Now) : -1;
    KeSetTimer(&KiTimer2Clock, Due, &KiTimer2Dpc);
}

static
VOID
KiTimer2Insert(
    _Inout_ PKTIMER2 Timer)
{
    PLIST_ENTRY Entry;

    ASSERT(!KiTimer2Inserted(Timer));

    for (Entry = KiTimer2Queue.Flink; Entry != &KiTimer2Queue; Entry = Entry->Flink)
    {
        if (CONTAINING_RECORD(Entry, KTIMER2, ListEntry)->DueTime[0] > Timer->DueTime[0])
            break;
    }

    InsertTailList(Entry, &Timer->ListEntry);
    KiTimer2Inserted(Timer) = TRUE;
}

static
VOID
NTAPI
KiTimer2Expire(
    _In_ PKDPC Dpc,
    _In_opt_ PVOID DeferredContext,
    _In_opt_ PVOID SystemArgument1,
    _In_opt_ PVOID SystemArgument2)
{
    PKTIMER2_CALLBACK Callback;
    PVOID CallbackContext;
    PKTIMER2 Timer;
    ULONG64 Now;

    UNREFERENCED_PARAMETER(Dpc);
    UNREFERENCED_PARAMETER(DeferredContext);
    UNREFERENCED_PARAMETER(SystemArgument1);
    UNREFERENCED_PARAMETER(SystemArgument2);

    KeAcquireSpinLockAtDpcLevel(&KiTimer2Lock);

    for (;;)
    {
        if (IsListEmpty(&KiTimer2Queue))
            break;

        Timer = CONTAINING_RECORD(KiTimer2Queue.Flink, KTIMER2, ListEntry);
        Now = KeQueryInterruptTime();
        if (Timer->DueTime[0] > Now)
            break;

        RemoveEntryList(&Timer->ListEntry);
        KiTimer2Inserted(Timer) = FALSE;

        if (Timer->Period != 0)
        {
            Timer->DueTime[0] += (ULONG64)Timer->Period;
            if (Timer->DueTime[0] <= Now)
                Timer->DueTime[0] = Now + (ULONG64)Timer->Period;

            KiTimer2Insert(Timer);
        }

        Callback = Timer->Callback;
        CallbackContext = Timer->CallbackContext;

        /* The owner may free the timer from its callback, so nothing of it is read afterwards */
        KeReleaseSpinLockFromDpcLevel(&KiTimer2Lock);
        if (Callback != NULL)
            Callback(Timer, CallbackContext);
        KeAcquireSpinLockAtDpcLevel(&KiTimer2Lock);
    }

    KiTimer2ArmClock();
    KeReleaseSpinLockFromDpcLevel(&KiTimer2Lock);
}

VOID
NTAPI
KeInitializeTimer2(
    _Out_ PKTIMER2 Timer,
    _In_opt_ PKTIMER2_CALLBACK Callback,
    _In_opt_ PVOID CallbackContext,
    _In_ ULONG Attributes)
{
    RtlZeroMemory(Timer, sizeof(*Timer));

    /* TODO: timers of this kind are not waitable; only the callback tells of expiry */
    Timer->Callback = Callback;
    Timer->CallbackContext = CallbackContext;
    Timer->TypeFlags = (UCHAR)(Attributes & KI_TIMER2_TYPE_FLAGS);
    InitializeListHead(&Timer->ListEntry);
}

BOOLEAN
NTAPI
KeSetTimer2(
    _Inout_ PKTIMER2 Timer,
    _In_ LONGLONG DueTime,
    _In_ LONGLONG Period,
    _In_opt_ PEXT_SET_PARAMETERS Parameters)
{
    LARGE_INTEGER SystemTime;
    BOOLEAN WasSet;
    ULONG64 Now;
    KIRQL OldIrql;

    /* TODO: the tolerable delay is not used to coalesce expirations */
    UNREFERENCED_PARAMETER(Parameters);

    ASSERT(Period >= 0);

    KeAcquireSpinLock(&KiTimer2Lock, &OldIrql);

    WasSet = KiTimer2Inserted(Timer);
    if (WasSet)
    {
        RemoveEntryList(&Timer->ListEntry);
        KiTimer2Inserted(Timer) = FALSE;
    }

    Now = KeQueryInterruptTime();
    if (DueTime < 0)
    {
        Timer->AbsoluteSystemTime = FALSE;
        Timer->DueTime[0] = Now + (ULONG64)(-DueTime);
    }
    else
    {
        /* TODO: an absolute timer is not moved when the system time is set */
        KeQuerySystemTime(&SystemTime);
        Timer->AbsoluteSystemTime = TRUE;
        Timer->DueTime[0] = (DueTime > SystemTime.QuadPart) ? Now + (ULONG64)(DueTime - SystemTime.QuadPart) : Now;
    }

    Timer->DueTime[1] = Timer->DueTime[0];
    Timer->Period = Period;

    KiTimer2Insert(Timer);
    KiTimer2ArmClock();

    KeReleaseSpinLock(&KiTimer2Lock, OldIrql);
    return WasSet;
}

BOOLEAN
NTAPI
KeCancelTimer2(
    _Inout_ PKTIMER2 Timer,
    _In_opt_ PVOID Parameters)
{
    BOOLEAN WasSet;
    KIRQL OldIrql;

    UNREFERENCED_PARAMETER(Parameters);

    KeAcquireSpinLock(&KiTimer2Lock, &OldIrql);

    WasSet = KiTimer2Inserted(Timer);
    if (WasSet)
    {
        RemoveEntryList(&Timer->ListEntry);
        InitializeListHead(&Timer->ListEntry);
        KiTimer2Inserted(Timer) = FALSE;
        KiTimer2ArmClock();
    }

    KeReleaseSpinLock(&KiTimer2Lock, OldIrql);
    return WasSet;
}
