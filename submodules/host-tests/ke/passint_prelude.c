/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Kernel shims for the passive-interrupt rollback regression test
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>

#define NTAPI
#define VOID void
#define IN
#define OUT
#define OPTIONAL
#define _In_
#define _Inout_
#define _In_opt_
#define _Out_
#define _Out_opt_
#define _Out_writes_to_(n, x)
#define _Inout_updates_(n)
#define UNREFERENCED_PARAMETER(x) ((void)(x))
#define ASSERT(x) assert(x)
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define APC_LEVEL 1
#define DISPATCH_LEVEL 2
#define HIGH_LEVEL 15
#define IO_NO_INCREMENT 0
#define CriticalWorkQueue 0
#define NonPagedPool 0
#define Executive 0
#define KernelMode 0
#define SynchronizationEvent 1

typedef unsigned char BOOLEAN;
typedef BOOLEAN *PBOOLEAN;
typedef unsigned char UCHAR;
typedef unsigned short USHORT;
typedef unsigned long ULONG;
typedef long LONG;
typedef unsigned long long ULONGLONG;
typedef unsigned char KIRQL;
typedef void *PVOID;
typedef struct _KINTERRUPT *PKINTERRUPT;

typedef struct _LIST_ENTRY
{
    struct _LIST_ENTRY *Flink;
    struct _LIST_ENTRY *Blink;
} LIST_ENTRY, *PLIST_ENTRY;

#define CONTAINING_RECORD(address, type, field) \
    ((type *)((char *)(address) - offsetof(type, field)))

typedef enum _KINTERRUPT_MODE
{
    LevelSensitive,
    Latched
} KINTERRUPT_MODE;

typedef BOOLEAN (NTAPI *PKSERVICE_ROUTINE)(PKINTERRUPT, PVOID);
typedef BOOLEAN (NTAPI *PKSYNCHRONIZE_ROUTINE)(PVOID);

typedef struct _KINTERRUPT
{
    LIST_ENTRY InterruptListEntry;
    PKSERVICE_ROUTINE ServiceRoutine;
    PVOID ServiceContext;
    ULONG Vector;
    KIRQL Irql;
    BOOLEAN Connected;
    KINTERRUPT_MODE Mode;
} KINTERRUPT;

typedef struct _EX_RUNDOWN_REF
{
    volatile LONG Count;
    volatile LONG RundownStarted;
} EX_RUNDOWN_REF, *PEX_RUNDOWN_REF;

typedef ULONG KSPIN_LOCK;
typedef ULONG EX_PUSH_LOCK, *PEX_PUSH_LOCK;
typedef struct _KEVENT
{
    int Signaled;
} KEVENT, *PKEVENT;

struct _KDPC;
typedef VOID (NTAPI *PKDEFERRED_ROUTINE)(struct _KDPC *, PVOID, PVOID, PVOID);
typedef struct _KDPC
{
    PKDEFERRED_ROUTINE DeferredRoutine;
    PVOID DeferredContext;
    volatile LONG Queued;
} KDPC, *PKDPC;

typedef VOID (NTAPI *PWORKER_THREAD_ROUTINE)(PVOID);
typedef struct _WORK_QUEUE_ITEM
{
    PWORKER_THREAD_ROUTINE Routine;
    PVOID Context;
    volatile LONG Queued;
} WORK_QUEUE_ITEM, *PWORK_QUEUE_ITEM;

static KIRQL ScenarioIrql = PASSIVE_LEVEL;
static int EnableResult = FALSE;
static int InjectDispatchDuringEnable = FALSE;
static int RunDpcDuringEnable = FALSE;
static int EnableCalls = 0;
static int DisableCalls = 0;
static int RemoveDpcCalls = 0;
static int FlushDpcCalls = 0;
static int RundownWaitCalls = 0;
static int RundownWaitIncomplete = 0;
static int WorkRuns = 0;
static int ServiceRuns = 0;
static void *LastAllocation;
static size_t LastAllocationSize;
static int LastAllocationFreed;
static KDPC *LastQueuedDpc;
static WORK_QUEUE_ITEM *LastQueuedWorkItem;

static KIRQL KeGetCurrentIrql(void)
{
    return ScenarioIrql;
}

static VOID KeEnterCriticalRegion(void) {}
static VOID KeLeaveCriticalRegion(void) {}
static VOID ExAcquirePushLockExclusive(PEX_PUSH_LOCK Lock) { (void)Lock; }
static VOID ExReleasePushLockExclusive(PEX_PUSH_LOCK Lock) { (void)Lock; }
static KIRQL KfRaiseIrql(KIRQL NewIrql)
{
    KIRQL OldIrql = ScenarioIrql;
    ScenarioIrql = NewIrql;
    return OldIrql;
}
static VOID KeLowerIrql(KIRQL NewIrql) { ScenarioIrql = NewIrql; }
static VOID KfLowerIrql(KIRQL NewIrql) { ScenarioIrql = NewIrql; }
static VOID KeAcquireSpinLockAtDpcLevel(KSPIN_LOCK *Lock) { (void)Lock; }
static VOID KeReleaseSpinLockFromDpcLevel(KSPIN_LOCK *Lock) { (void)Lock; }
static VOID KeMemoryBarrier(void) {}

static VOID InsertTailList(PLIST_ENTRY ListHead, PLIST_ENTRY Entry)
{
    Entry->Flink = ListHead;
    Entry->Blink = ListHead->Blink;
    ListHead->Blink->Flink = Entry;
    ListHead->Blink = Entry;
}

static VOID RemoveEntryList(PLIST_ENTRY Entry)
{
    Entry->Blink->Flink = Entry->Flink;
    Entry->Flink->Blink = Entry->Blink;
}

static LONG InterlockedExchange(volatile LONG *Target, LONG Value)
{
    LONG Old = *Target;
    *Target = Value;
    return Old;
}

static LONG InterlockedCompareExchange(volatile LONG *Target, LONG Exchange, LONG Comparand)
{
    LONG Old = *Target;
    if (Old == Comparand) *Target = Exchange;
    return Old;
}

static PVOID ExAllocatePoolZero(ULONG PoolType, size_t Size, ULONG Tag)
{
    PVOID Block;
    (void)PoolType;
    (void)Tag;
    Block = calloc(1, Size);
    if (Block != NULL)
    {
        LastAllocation = Block;
        LastAllocationSize = Size;
        LastAllocationFreed = FALSE;
    }
    return Block;
}

static VOID ExFreePoolWithTag(PVOID Block, ULONG Tag)
{
    (void)Tag;
    if (Block == LastAllocation) LastAllocationFreed = TRUE;
    free(Block);
}

static VOID ExInitializeRundownProtection(PEX_RUNDOWN_REF RunRef)
{
    RunRef->Count = 0;
    RunRef->RundownStarted = FALSE;
}

static BOOLEAN ExAcquireRundownProtection(PEX_RUNDOWN_REF RunRef)
{
    if (RunRef->RundownStarted) return FALSE;
    RunRef->Count++;
    return TRUE;
}

static VOID ExReleaseRundownProtection(PEX_RUNDOWN_REF RunRef)
{
    ASSERT(RunRef->Count > 0);
    RunRef->Count--;
}

static VOID KeInitializeDpc(PKDPC Dpc, PKDEFERRED_ROUTINE DeferredRoutine, PVOID DeferredContext)
{
    Dpc->DeferredRoutine = DeferredRoutine;
    Dpc->DeferredContext = DeferredContext;
    Dpc->Queued = FALSE;
}

static VOID ExInitializeWorkItem(PWORK_QUEUE_ITEM WorkItem, PWORKER_THREAD_ROUTINE Routine, PVOID Context)
{
    WorkItem->Routine = Routine;
    WorkItem->Context = Context;
    WorkItem->Queued = FALSE;
}

static VOID KeInitializeEvent(PKEVENT Event, int Type, BOOLEAN State)
{
    (void)Type;
    Event->Signaled = State;
}

static int KeWaitForSingleObject(PKEVENT Event, int WaitReason, int WaitMode, BOOLEAN Alertable, void *Timeout)
{
    (void)Event;
    (void)WaitReason;
    (void)WaitMode;
    (void)Alertable;
    (void)Timeout;
    return 0;
}

static LONG KeSetEvent(PKEVENT Event, int Increment, BOOLEAN Wait)
{
    LONG Old = Event->Signaled;
    (void)Increment;
    (void)Wait;
    Event->Signaled = TRUE;
    return Old;
}

static VOID ExQueueWorkItem(PWORK_QUEUE_ITEM WorkItem, ULONG QueueType)
{
    (void)QueueType;
    ASSERT(!WorkItem->Queued);
    WorkItem->Queued = TRUE;
    LastQueuedWorkItem = WorkItem;
}

static BOOLEAN KeInsertQueueDpc(PKDPC Dpc, PVOID SystemArgument1, PVOID SystemArgument2)
{
    (void)SystemArgument1;
    (void)SystemArgument2;
    if (Dpc->Queued) return FALSE;
    Dpc->Queued = TRUE;
    LastQueuedDpc = Dpc;
    return TRUE;
}

static BOOLEAN KeRemoveQueueDpc(PKDPC Dpc);
static VOID KeFlushQueuedDpcs(void);
static VOID ExWaitForRundownProtectionRelease(PEX_RUNDOWN_REF RunRef);
static BOOLEAN HalEnableSystemInterrupt(ULONG Vector, KIRQL Irql, KINTERRUPT_MODE InterruptMode);
static VOID HalDisableSystemInterrupt(ULONG Vector, KIRQL Irql);
