/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Check that a kernel APC queued while its thread runs the delivery loop is delivered or stays pending
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TRUE 1
#define FALSE 0
#define FASTCALL
#define NTAPI
#define FORCEINLINE static inline
#define _In_
#define _In_opt_
#define _Inout_
#define ASSERT(x) do { if (!(x)) { printf("  ASSERT %s\n", #x); fflush(stdout); abort(); } } while (0)
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef void VOID, *PVOID;
typedef unsigned char BOOLEAN, UCHAR, KIRQL;
typedef signed char CCHAR;
typedef short SHORT;
typedef int KPRIORITY, KLOCK_QUEUE_HANDLE;
typedef unsigned int ULONG;
typedef enum { KernelMode, UserMode } KPROCESSOR_MODE;
enum { OriginalApcEnvironment, AttachedApcEnvironment, CurrentApcEnvironment, InsertApcEnvironment };
enum { PASSIVE_LEVEL, APC_LEVEL, DISPATCH_LEVEL };
enum { Running = 2, Waiting = 5 };
enum { STATUS_USER_APC = 0xC0, STATUS_KERNEL_APC = 0x100 };
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef struct _KTRAP_FRAME *PKTRAP_FRAME;
typedef struct _KEXCEPTION_FRAME *PKEXCEPTION_FRAME;
typedef struct _KAPC KAPC, *PKAPC;
typedef VOID (*PKNORMAL_ROUTINE)(PVOID, PVOID, PVOID);
typedef VOID (*PKKERNEL_ROUTINE)(PKAPC, PKNORMAL_ROUTINE *, PVOID *, PVOID *, PVOID *);

/* PendingAt[0] is what every processor sees, [1] is the store buffer of the delivering one */
typedef struct
{
    LIST_ENTRY ApcListHead[2];
    BOOLEAN KernelApcInProgress, PendingAt[2], UserApcPending;
} KAPC_STATE, *PKAPC_STATE;

typedef struct
{
    KAPC_STATE ApcState;
    PKAPC_STATE ApcStatePointer[2];
    SHORT SpecialApcDisable, KernelApcDisable;
    BOOLEAN Alertable;
    UCHAR State, ApcStateIndex, WaitIrql, WaitMode, NextProcessor;
} KTHREAD, *PKTHREAD;

struct _KAPC
{
    PKTHREAD Thread;
    LIST_ENTRY ApcListEntry;
    PKKERNEL_ROUTINE KernelRoutine;
    PKNORMAL_ROUTINE NormalRoutine;
    PVOID NormalContext, SystemArgument1, SystemArgument2;
    CCHAR ApcStateIndex, ApcMode;
    BOOLEAN Inserted;
};

static KTHREAD Target;
static KAPC First, Second;
static BOOLEAN Queueing, Buffered, ApcLocked, LoseInterrupts;
static unsigned Point, QueueAt, Delivered, Interrupts;

static unsigned PendingSlot(VOID)
{
    if (Queueing)
        return 0;
    Buffered = TRUE;
    return 1;
}
#define KernelApcPending PendingAt[PendingSlot()]

/* A fence or a locked instruction makes the store visible; without one it may stay behind any number of later reads */
static VOID DrainStoreBuffer(VOID)
{
    if (Buffered)
        Target.ApcState.PendingAt[0] = Target.ApcState.PendingAt[1];
    Buffered = FALSE;
}

static VOID InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Flink->Blink = Entry->Blink;
    Entry->Blink->Flink = Entry->Flink;
    return Entry->Flink == Entry->Blink;
}
static VOID InsertHeadList(PLIST_ENTRY Head, PLIST_ENTRY Entry)
{
    Entry->Flink = Head->Flink;
    Entry->Blink = Head;
    Head->Flink->Blink = Entry;
    Head->Flink = Entry;
}
static VOID InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry) { InsertHeadList(Head->Blink, Entry); }

static PKTHREAD KeGetCurrentThread(VOID) { return &Target; }
static KIRQL KeGetCurrentIrql(VOID) { return Queueing ? DISPATCH_LEVEL : APC_LEVEL; }
static VOID KeLowerIrql(KIRQL Irql) { (void)Irql; }
static VOID KfRaiseIrql(KIRQL Irql) { (void)Irql; }
static VOID KeMemoryBarrier(VOID) { if (!Queueing) DrainStoreBuffer(); }
static VOID KiAcquireThreadLock(PKTHREAD Thread) { (void)Thread; }
static VOID KiReleaseThreadLock(PKTHREAD Thread) { (void)Thread; }
static VOID KiAcquireApcLockRaiseToSynch(PKTHREAD Thread, KLOCK_QUEUE_HANDLE *Handle)
{
    (void)Thread;
    (void)Handle;
    ASSERT(!ApcLocked);
    ApcLocked = TRUE;
    DrainStoreBuffer();
}
static VOID KiReleaseApcLock(KLOCK_QUEUE_HANDLE *Handle) { (void)Handle; ASSERT(ApcLocked); ApcLocked = FALSE; }
static VOID KiUnwaitThread(PKTHREAD Thread, int Status, KPRIORITY Boost) { (void)Thread; (void)Status; (void)Boost; abort(); }
static VOID KiRequestApcInterrupt(BOOLEAN Needed, UCHAR Processor) { (void)Processor; Interrupts += Needed && !LoseInterrupts; }
static VOID KiCheckForKernelApcDelivery(VOID) { abort(); }
static VOID KiInitializeUserApc(PKEXCEPTION_FRAME E, PKTRAP_FRAME T, PKNORMAL_ROUTINE N, PVOID C, PVOID A, PVOID B)
{
    (void)E; (void)T; (void)N; (void)C; (void)A; (void)B;
    abort();
}
static VOID KiSchedulerApcTerminate(PKAPC Apc, PKNORMAL_ROUTINE *N, PVOID *C, PVOID *A, PVOID *B)
{
    (void)Apc; (void)N; (void)C; (void)A; (void)B;
    abort();
}

static VOID OtherProcessorMayQueue(VOID);
static BOOLEAN IsListEmpty(PLIST_ENTRY Head)
{
    BOOLEAN Empty;

    OtherProcessorMayQueue();
    Empty = Head->Flink == Head;
    OtherProcessorMayQueue();
    return Empty;
}

#include "apc_delivery_order_code.h"

static VOID CountDelivery(PKAPC Apc, PKNORMAL_ROUTINE *N, PVOID *C, PVOID *A, PVOID *B)
{
    (void)Apc; (void)N; (void)C; (void)A; (void)B;
    Delivered++;
}

static VOID Queue(PKAPC Apc)
{
    memset(Apc, 0, sizeof(*Apc));
    Apc->Thread = &Target;
    Apc->KernelRoutine = CountDelivery;
    Queueing = TRUE;
    KiInsertQueueApc(Apc, 0);
    Queueing = FALSE;
}

/* The APC lock keeps the other processor out; anywhere else it can queue its APC */
static VOID OtherProcessorMayQueue(VOID)
{
    if (!ApcLocked && Point++ == QueueAt)
        Queue(&Second);
}

static BOOLEAN Run(BOOLEAN AlreadyQueued, unsigned When, BOOLEAN *Passed)
{
    unsigned Queued = AlreadyQueued + 1;
    BOOLEAN Pending, Left;

    memset(&Target, 0, sizeof(Target));
    InitializeListHead(&Target.ApcState.ApcListHead[KernelMode]);
    InitializeListHead(&Target.ApcState.ApcListHead[UserMode]);
    Target.ApcStatePointer[OriginalApcEnvironment] = &Target.ApcState;
    Target.State = Running;
    Point = Delivered = Interrupts = 0;
    Buffered = ApcLocked = FALSE;
    QueueAt = When;
    if (AlreadyQueued)
        Queue(&First);

    OtherProcessorMayQueue();
    KiDeliverApcList(KernelMode, NULL, NULL);
    DrainStoreBuffer();
    if (Point <= When)
        return FALSE;

    Left = Target.ApcState.ApcListHead[KernelMode].Flink != &Target.ApcState.ApcListHead[KernelMode];
    Pending = Target.ApcState.PendingAt[0];
    *Passed = Left ? Pending && Interrupts == Queued : Delivered == Queued;
    printf("%s %s, other processor queues at point %u: %u of %u delivered, pending %u, %u interrupts\n",
           *Passed ? "ok  " : "FAIL", AlreadyQueued ? "one APC queued" : "empty list", When, Delivered, Queued, Pending, Interrupts);
    return TRUE;
}

int main(int argc, char **argv)
{
    unsigned When, Cases = 0, Failures = 0;
    int AlreadyQueued;
    BOOLEAN Passed;

    LoseInterrupts = argc > 1 && !strcmp(argv[1], "lose-interrupts");
    for (AlreadyQueued = 0; AlreadyQueued <= 1; AlreadyQueued++)
    {
        for (When = 0; Run(AlreadyQueued, When, &Passed); When++)
        {
            Cases++;
            Failures += !Passed;
        }
    }

    printf("%u cases, %u failures\n", Cases, Failures);
    return Failures != 0;
}
