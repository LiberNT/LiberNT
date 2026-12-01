/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     Owner retirement queue consumed through the real session attach-target code: fence, park, wake and drain
 * COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
 */

#include "mmharness.h"
#include "ntsessionshim.h"
#include <pthread.h>
#include <sched.h>
#include <unistd.h>

#ifndef DISPATCH_LEVEL
#define DISPATCH_LEVEL 2
#endif
#define IO_NO_INCREMENT 0
#define ReadAcquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define PAGED_CODE() MI_ASSERT(MiHostIrql == PASSIVE_LEVEL)
typedef enum { RetireNotificationEvent } RETIRE_EVENT_TYPE;
typedef enum { RetireDelayedWorkQueue } RETIRE_WORK_QUEUE_TYPE;
#define NotificationEvent RetireNotificationEvent
#define DelayedWorkQueue RetireDelayedWorkQueue
#define Executive 0
#define KernelMode 0
typedef struct { pthread_mutex_t Mutex; pthread_cond_t Cond; int Signaled; } KEVENT, *PKEVENT;
typedef VOID (NTAPI *PWORKER_THREAD_ROUTINE)(PVOID);
typedef struct { LIST_ENTRY List; PWORKER_THREAD_ROUTINE WorkerRoutine; PVOID Parameter; } WORK_QUEUE_ITEM, *PWORK_QUEUE_ITEM;

static volatile LONG RetireWorkQueued;
static PWORK_QUEUE_ITEM RetireQueuedItems[4];
static pthread_mutex_t RetireWorkLock = PTHREAD_MUTEX_INITIALIZER;
#define InterlockedExchange(p, n) __atomic_exchange_n(p, n, __ATOMIC_SEQ_CST)
static volatile LONG RetireWakeRunning, RetireWakeMaxRunning;
static VOID (*RetireQueueHook)(PWORK_QUEUE_ITEM Item);

static VOID KeInitializeSpinLock(KSPIN_LOCK *Lock) { *Lock = 0; }
static VOID
KeAcquireSpinLock(KSPIN_LOCK *Lock, PKIRQL OldIrql)
{
    MI_ASSERT(MiHostIrql <= DISPATCH_LEVEL);
    while (__atomic_exchange_n(Lock, 1, __ATOMIC_ACQUIRE) != 0)
        sched_yield();
    *OldIrql = MiHostIrql;
    MiHostIrql = DISPATCH_LEVEL;
}
static VOID
KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL OldIrql)
{
    MI_ASSERT(MiHostIrql == DISPATCH_LEVEL);
    MiHostIrql = OldIrql;
    __atomic_store_n(Lock, 0, __ATOMIC_RELEASE);
}
static VOID
KeInitializeEvent(PKEVENT Event, int Type, BOOLEAN State)
{
    (void)Type;
    pthread_mutex_init(&Event->Mutex, NULL);
    pthread_cond_init(&Event->Cond, NULL);
    Event->Signaled = State;
}
static LONG
KeSetEvent(PKEVENT Event, LONG Increment, BOOLEAN Wait)
{
    (void)Increment; (void)Wait;
    pthread_mutex_lock(&Event->Mutex);
    Event->Signaled = 1;
    pthread_cond_broadcast(&Event->Cond);
    pthread_mutex_unlock(&Event->Mutex);
    return 0;
}
static VOID
KeClearEvent(PKEVENT Event)
{
    pthread_mutex_lock(&Event->Mutex);
    Event->Signaled = 0;
    pthread_mutex_unlock(&Event->Mutex);
}
static NTSTATUS
KeWaitForSingleObject(PVOID Object, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    PKEVENT Event = Object;
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    MI_ASSERT(MiHostIrql == PASSIVE_LEVEL);
    pthread_mutex_lock(&Event->Mutex);
    while (!Event->Signaled)
        pthread_cond_wait(&Event->Cond, &Event->Mutex);
    pthread_mutex_unlock(&Event->Mutex);
    return STATUS_SUCCESS;
}
#define ExInitializeWorkItem(Item, Routine, Context) \
    do { (Item)->WorkerRoutine = (Routine); (Item)->Parameter = (Context); } while (0)
static VOID
ExQueueWorkItem(PWORK_QUEUE_ITEM Item, int Type)
{
    (void)Type;
    LONG Index;

    pthread_mutex_lock(&RetireWorkLock);
    MI_ASSERT(RetireWorkQueued < 4);
    for (Index = 0; Index < RetireWorkQueued; Index++)
        MI_ASSERT(RetireQueuedItems[Index] != Item);
    RetireQueuedItems[RetireWorkQueued] = Item;
    __atomic_add_fetch(&RetireWorkQueued, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&RetireWorkLock);
    if (RetireQueueHook != NULL)
        RetireQueueHook(Item);
}

static VOID (*RetirePointHook)(PVOID Queue, int Point);
#define ExpRetireTestPoint(Queue, Point) do { if (RetirePointHook != NULL) RetirePointHook((Queue), (Point)); } while (0)

typedef KSPIN_LOCK *PKSPIN_LOCK;
typedef BOOLEAN *PRETIRE_BOOLEAN;
#define PBOOLEAN PRETIRE_BOOLEAN
#include "exretire_host.inc"

static void
SessionProcessInitialize(PEPROCESS Process, PMI_PROCESS Native)
{
    RtlZeroMemory(Process, sizeof(*Process));
    RtlZeroMemory(Native, sizeof(*Native));
    Process->Pcb.Owner = Process;
    Process->References = 1;
    Process->AddressSpaceInitialized = 2;
    Process->Vm.VmWorkingSetList = Native;
    CHECK(NT_SUCCESS(MiAddressSpaceCreate(MiSessionTestSystem, &Native->Space)));
    CHECK(Native->Space.RootFrame != MI_FRAME_INVALID && Native->Space.RootFrame != 0);
}

static BOOLEAN
RunQueuedWorker(void)
{
    PWORK_QUEUE_ITEM Item;
    LONG Index;

    pthread_mutex_lock(&RetireWorkLock);
    if (RetireWorkQueued == 0)
    {
        pthread_mutex_unlock(&RetireWorkLock);
        return FALSE;
    }
    Item = RetireQueuedItems[0];
    for (Index = 1; Index < RetireWorkQueued; Index++)
        RetireQueuedItems[Index - 1] = RetireQueuedItems[Index];
    __atomic_sub_fetch(&RetireWorkQueued, 1, __ATOMIC_SEQ_CST);
    pthread_mutex_unlock(&RetireWorkLock);
    if (Item->WorkerRoutine == ExpRetireQueueWakeWorker)
    {
        LONG Running = __atomic_add_fetch(&RetireWakeRunning, 1, __ATOMIC_SEQ_CST);
        LONG Max = RetireWakeMaxRunning;

        while (Running > Max && !__atomic_compare_exchange_n(&RetireWakeMaxRunning, &Max, Running, 0,
                                                              __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
            ;
        Item->WorkerRoutine(Item->Parameter);
        __atomic_sub_fetch(&RetireWakeRunning, 1, __ATOMIC_SEQ_CST);
        return TRUE;
    }
    Item->WorkerRoutine(Item->Parameter);
    return TRUE;
}

typedef struct _RETIRE_ITEM
{
    EX_RETIRE_ENTRY Link;
    PEX_RETIRE_QUEUE Queue;
    PVOID Session;
    MM_SESSION_TARGET_WAIT Wait;
    volatile LONG Runs;
    volatile LONG Parks;
    volatile LONG Abandoned;
    volatile LONG DrainRuns;
    volatile LONG Deferred;
    PEPROCESS RanIn;
} RETIRE_ITEM, *PRETIRE_ITEM;

#define RETIRE_RETRY_LIMIT 4
static volatile LONG RetireGate, RetireGateWaiting, RetireFrees;
static PRETIRE_ITEM RetireInsertDuringRun;

static VOID NTAPI
RetireWoken(PVOID Context)
{
    PRETIRE_ITEM Item = Context;

    ExSignalRetireWake(Item->Queue, &Item->Link);
}

static PVOID RetireJoinSession;
static pthread_mutex_t RetireFakeMmLock = PTHREAD_MUTEX_INITIALIZER;

static VOID NTAPI
RetireJoin(PEX_RETIRE_QUEUE Queue)
{
    (void)Queue;
    if (RetireJoinSession != NULL)
    {
        MmJoinSessionTargets(RetireJoinSession);
        return;
    }
    pthread_mutex_lock(&RetireFakeMmLock);
    pthread_mutex_unlock(&RetireFakeMmLock);
}

static VOID NTAPI
RetireComplete(PEX_RETIRE_QUEUE Queue, PEX_RETIRE_ENTRY Entry)
{
    (void)Queue;
    CHECK(Entry->State == ExRetireEntryIdle);
}

static BOOLEAN NTAPI
RetireCancelPark(PEX_RETIRE_QUEUE Queue, PEX_RETIRE_ENTRY Entry)
{
    PRETIRE_ITEM Item = CONTAINING_RECORD(Entry, RETIRE_ITEM, Link);

    CHECK(Item->Queue == Queue);
    return MmCancelSessionTarget(Item->Session, &Item->Wait);
}

static VOID NTAPI
RetireRoutine(PEX_RETIRE_QUEUE Queue, PEX_RETIRE_ENTRY Entry, BOOLEAN Draining)
{
    PRETIRE_ITEM Item = CONTAINING_RECORD(Entry, RETIRE_ITEM, Link);
    KAPC_STATE State;
    ULONG Generation, Attempt;
    NTSTATUS Status;

    CHECK(Item->Queue == Queue);
    if (MI_ATOMIC_READ32(&RetireGate))
    {
        __atomic_store_n(&RetireGateWaiting, 1, __ATOMIC_SEQ_CST);
        while (MI_ATOMIC_READ32(&RetireGate))
            sched_yield();
    }
    if (RetireInsertDuringRun != NULL)
    {
        PRETIRE_ITEM Nested = RetireInsertDuringRun;

        RetireInsertDuringRun = NULL;
        CHECK(ExInsertRetireQueue(Queue, &Nested->Link));
    }
    for (Attempt = 0;; Attempt++)
    {
        if (Attempt == RETIRE_RETRY_LIMIT)
        {
            ExParkRetireEntry(Queue, Entry);
            ExSignalRetireWake(Queue, Entry);
            InterlockedIncrement(&Item->Deferred);
            return;
        }
        Status = MmAttachSessionTarget(Item->Session, &State, &Generation);
        if (NT_SUCCESS(Status))
        {
            Item->RanIn = MiSessionTestCurrent;
            InterlockedIncrement(&Item->Runs);
            MmDetachSession(Item->Session, &State);
            return;
        }
        if (Draining)
        {
            Item->RanIn = MiSessionTestCurrent;
            InterlockedIncrement(&Item->DrainRuns);
            return;
        }
        Item->Wait.Routine = RetireWoken;
        Item->Wait.Context = Item;
        ExParkRetireEntry(Queue, Entry);
        Status = MmParkSessionTarget(Item->Session, Generation, &Item->Wait);
        if (Status == STATUS_PENDING)
        {
            InterlockedIncrement(&Item->Parks);
            return;
        }
        ExResumeRetireEntry(Queue, Entry);
        if (Status == STATUS_PROCESS_IS_TERMINATING)
        {
            InterlockedIncrement(&Item->Abandoned);
            ExGiveRetireEntryToDrain(Queue, Entry);
            return;
        }
        CHECK(Status == STATUS_RETRY);
    }
}

static VOID NTAPI
RetireFree(PEX_RETIRE_QUEUE Queue)
{
    (void)Queue;
    InterlockedIncrement(&RetireFrees);
}

static void
RetireItemInit(PRETIRE_ITEM Item, PEX_RETIRE_QUEUE Queue, PVOID Session)
{
    RtlZeroMemory(Item, sizeof(*Item));
    InitializeListHead(&Item->Link.Link);
    Item->Queue = Queue;
    Item->Session = Session;
}

typedef struct _RETIRE_THREAD
{
    PEX_RETIRE_QUEUE Queue;
    PEPROCESS Current;
    volatile LONG Done;
    ULONG Drained;
} RETIRE_THREAD;

static void *
RetireWorkerThread(void *Parameter)
{
    RETIRE_THREAD *Thread = Parameter;

    MiSessionTestCurrent = Thread->Current;
    CHECK(RunQueuedWorker());
    __atomic_store_n(&Thread->Done, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void *
RetireFenceThread(void *Parameter)
{
    RETIRE_THREAD *Thread = Parameter;

    MiSessionTestCurrent = Thread->Current;
    ExFenceRetireQueue(Thread->Queue);
    __atomic_store_n(&Thread->Done, 1, __ATOMIC_SEQ_CST);
    return NULL;
}

static void
RetireFenceMidItem(void)
{
    struct _EPROCESS_HOST Leader, Member, Outsider;
    MI_PROCESS Native[3];
    EX_RETIRE_QUEUE Queue;
    RETIRE_ITEM First, Second;
    RETIRE_THREAD Worker = { &Queue, NULL, 0, 0 }, Fence = { &Queue, NULL, 0, 0 };
    pthread_t WorkerHandle, FenceHandle;
    PVOID Session;
    ULONG Id;
    int Wait;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Member, &Native[1]);
    SessionProcessInitialize(&Outsider, &Native[2]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Member);
    MiSessionPublishProcess(&Member);
    Session = MmGetSessionById(Id);
    RetireJoinSession = Session;
    MiSessionTestCurrent = &Outsider;

    RetireFrees = 0;
    ExInitializeRetireQueue(&Queue, RetireRoutine, RetireCancelPark, RetireJoin, RetireComplete, RetireFree);
    RetireItemInit(&First, &Queue, Session);
    RetireItemInit(&Second, &Queue, Session);
    CHECK(ExInsertRetireQueue(&Queue, &First.Link));
    CHECK(ExInsertRetireQueue(&Queue, &Second.Link));

    __atomic_store_n(&RetireGate, 1, __ATOMIC_SEQ_CST);
    RetireGateWaiting = 0;
    Worker.Current = &Outsider;
    Fence.Current = &Outsider;
    CHECK(pthread_create(&WorkerHandle, NULL, RetireWorkerThread, &Worker) == 0);
    while (!MI_ATOMIC_READ32(&RetireGateWaiting))
        sched_yield();
    CHECK(pthread_create(&FenceHandle, NULL, RetireFenceThread, &Fence) == 0);
    for (Wait = 0; Wait < 50; Wait++)
        usleep(1000);
    CHECK(!MI_ATOMIC_READ32(&Fence.Done));
    __atomic_store_n(&RetireGate, 0, __ATOMIC_SEQ_CST);
    pthread_join(WorkerHandle, NULL);
    pthread_join(FenceHandle, NULL);
    CHECK(First.Runs == 1 && First.RanIn == (PEPROCESS)&Member && Second.Runs == 0);

    CHECK(ExDrainRetireQueue(&Queue) == 1);
    CHECK(Second.Runs == 1 && Second.RanIn == (PEPROCESS)&Member);
    CHECK(MiSessionTestCurrent == (PEPROCESS)&Outsider);
    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Outsider;
    MiSessionRemoveProcess(&Member);
    RetireJoinSession = NULL;
    MmQuitNextSession(Session);
    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
RetireParkWakeAndGaps(void)
{
    struct _EPROCESS_HOST Leader, Late, Pending, Outsider;
    MI_PROCESS Native[4];
    EX_RETIRE_QUEUE Queue;
    RETIRE_ITEM Item;
    PVOID Session;
    ULONG Id;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Late, &Native[1]);
    SessionProcessInitialize(&Pending, &Native[2]);
    SessionProcessInitialize(&Outsider, &Native[3]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Late);
    MiSessionAddProcess(&Pending);
    Session = MmGetSessionById(Id);
    RetireJoinSession = Session;
    MiSessionTestCurrent = &Outsider;

    RetireFrees = 0;
    ExInitializeRetireQueue(&Queue, RetireRoutine, RetireCancelPark, RetireJoin, RetireComplete, RetireFree);

    RetireItemInit(&Item, &Queue, Session);
    CHECK(ExInsertRetireQueue(&Queue, &Item.Link));
    CHECK(RunQueuedWorker());
    CHECK(Item.Runs == 0 && Item.Parks == 1 && Item.Wait.Parked);
    CHECK(!MI_ATOMIC_READ32(&RetireWorkQueued));
    MiSessionPublishProcess(&Late);
    CHECK(!Item.Wait.Parked && Item.Link.WakeFired && MI_ATOMIC_READ32(&RetireWorkQueued));
    CHECK(RunQueuedWorker());
    CHECK(Item.Link.State == ExRetireEntryRunnable && Queue.WakeQueued == 0);
    CHECK(RunQueuedWorker());
    CHECK(Item.Runs == 1 && Item.RanIn == (PEPROCESS)&Late && Item.Link.State == ExRetireEntryIdle);

    MiSessionProcessCleaned(&Late);
    RetireItemInit(&Item, &Queue, Session);
    CHECK(ExInsertRetireQueue(&Queue, &Item.Link));
    CHECK(RunQueuedWorker());
    CHECK(Item.Runs == 0 && Item.Parks == 1 && Item.Wait.Parked);

    ExFenceRetireQueue(&Queue);
    CHECK(!Item.Wait.Parked && Item.Link.State == ExRetireEntryDrainOwned);
    CHECK(ExDrainRetireQueue(&Queue) == 1);
    CHECK(Item.Runs == 0 && Item.DrainRuns == 1 && Item.RanIn == (PEPROCESS)&Outsider);
    CHECK(ExSealRetireQueue(&Queue));
    RetireItemInit(&Item, &Queue, Session);
    CHECK(!ExInsertRetireQueue(&Queue, &Item.Link));
    CHECK(Item.Link.State == ExRetireEntryIdle && !MI_ATOMIC_READ32(&RetireWorkQueued));

    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Outsider;
    MiSessionRemoveProcess(&Pending);
    MiSessionRemoveProcess(&Late);
    RetireJoinSession = NULL;
    MmQuitNextSession(Session);
    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
RetireProducerDuringDrain(void)
{
    struct _EPROCESS_HOST Leader, Member, Outsider;
    MI_PROCESS Native[3];
    EX_RETIRE_QUEUE Queue;
    RETIRE_ITEM First, Nested;
    PVOID Session;
    ULONG Id;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Member, &Native[1]);
    SessionProcessInitialize(&Outsider, &Native[2]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Member);
    MiSessionPublishProcess(&Member);
    Session = MmGetSessionById(Id);
    RetireJoinSession = Session;
    MiSessionTestCurrent = &Outsider;

    RetireFrees = 0;
    ExInitializeRetireQueue(&Queue, RetireRoutine, RetireCancelPark, RetireJoin, RetireComplete, RetireFree);
    RetireItemInit(&First, &Queue, Session);
    RetireItemInit(&Nested, &Queue, Session);
    ExFenceRetireQueue(&Queue);
    CHECK(ExInsertRetireQueue(&Queue, &First.Link));
    CHECK(!MI_ATOMIC_READ32(&RetireWorkQueued));
    RetireInsertDuringRun = &Nested;
    CHECK(ExDrainRetireQueue(&Queue) == 2);
    CHECK(First.Runs == 1 && Nested.Runs == 1 && RetireInsertDuringRun == NULL);
    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Outsider;
    MiSessionRemoveProcess(&Member);
    RetireJoinSession = NULL;
    MmQuitNextSession(Session);
    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

static void
RetireEndingWhileParked(void)
{
    struct _EPROCESS_HOST Leader, Pending, Outsider;
    MI_PROCESS Native[3];
    EX_RETIRE_QUEUE Queue;
    RETIRE_ITEM Item;
    PVOID Session;
    ULONG Id;

    SessionProcessInitialize(&Leader, &Native[0]);
    SessionProcessInitialize(&Pending, &Native[1]);
    SessionProcessInitialize(&Outsider, &Native[2]);
    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionCreate(&Id) == STATUS_SUCCESS);
    MiSessionAddProcess(&Pending);
    Session = MmGetSessionById(Id);
    RetireJoinSession = Session;
    MiSessionTestCurrent = &Outsider;

    RetireFrees = 0;
    ExInitializeRetireQueue(&Queue, RetireRoutine, RetireCancelPark, RetireJoin, RetireComplete, RetireFree);
    RetireItemInit(&Item, &Queue, Session);
    CHECK(ExInsertRetireQueue(&Queue, &Item.Link));
    CHECK(RunQueuedWorker());
    CHECK(Item.Parks == 1 && Item.Wait.Parked && Item.Link.State == ExRetireEntryParked);

    MiSessionProcessCleaned(&Pending);
    CHECK(!Item.Wait.Parked && Item.Link.WakeFired && Queue.WakeQueued == 1);
    CHECK(RunQueuedWorker());
    CHECK(Item.Link.State == ExRetireEntryRunnable && MI_ATOMIC_READ32(&RetireWorkQueued));
    CHECK(RunQueuedWorker());
    CHECK(Item.Runs == 0 && Item.Abandoned == 1 && Item.Link.State == ExRetireEntryDrainOwned);

    ExFenceRetireQueue(&Queue);
    CHECK(ExDrainRetireQueue(&Queue) == 1);
    CHECK(Item.DrainRuns == 1 && Item.RanIn == (PEPROCESS)&Outsider && Item.Link.State == ExRetireEntryIdle);
    CHECK(ExSealRetireQueue(&Queue));
    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);

    MiSessionTestCurrent = &Leader;
    CHECK(MmSessionDelete(Id) == STATUS_SUCCESS);
    MiSessionTestCurrent = &Outsider;
    MiSessionRemoveProcess(&Pending);
    RetireJoinSession = NULL;
    MmQuitNextSession(Session);
    MiSessionRemoveProcess(&Leader);
    MiSessionRemoveProcess(&Outsider);
    CHECK(MiSessionTestAllocations == 0);
    MiSessionTestCurrent = NULL;
}

typedef struct _PARK_ITEM
{
    EX_RETIRE_ENTRY Link;
    volatile LONG Parks;
    volatile LONG Completions;
    volatile LONG DrainRuns;
} PARK_ITEM, *PPARK_ITEM;

static VOID NTAPI
ParkOnceRoutine(PEX_RETIRE_QUEUE Queue, PEX_RETIRE_ENTRY Entry, BOOLEAN Draining)
{
    PPARK_ITEM Item = CONTAINING_RECORD(Entry, PARK_ITEM, Link);

    if (Draining)
    {
        InterlockedIncrement(&Item->DrainRuns);
        return;
    }
    if (MI_ATOMIC_READ32(&Item->Parks) == 0)
    {
        InterlockedIncrement(&Item->Parks);
        ExParkRetireEntry(Queue, Entry);
        return;
    }
    InterlockedIncrement(&Item->Completions);
}

static BOOLEAN NTAPI
ParkCancelFired(PEX_RETIRE_QUEUE Queue, PEX_RETIRE_ENTRY Entry)
{
    (void)Queue;
    return !Entry->WakeFired;
}

#define PARK_ITEMS 4

typedef struct _WAKE_STRESS
{
    EX_RETIRE_QUEUE *Queue;
    PARK_ITEM *Items;
    volatile LONG Stop;
} WAKE_STRESS;

static void *
WakeSignalThread(void *Parameter)
{
    WAKE_STRESS *Stress = Parameter;
    int Index;

    MiHostIrql = PASSIVE_LEVEL;
    for (Index = 0; Index < PARK_ITEMS; Index++)
    {
        usleep(200);
        ExSignalRetireWake(Stress->Queue, &Stress->Items[Index].Link);
    }
    return NULL;
}

static void *
WakeExecutorThread(void *Parameter)
{
    WAKE_STRESS *Stress = Parameter;

    MiHostIrql = PASSIVE_LEVEL;
    while (!MI_ATOMIC_READ32(&Stress->Stop))
    {
        if (!RunQueuedWorker())
            sched_yield();
    }
    return NULL;
}

static void
RetireWakeIdleRace(void)
{
    EX_RETIRE_QUEUE Queue;
    PARK_ITEM Items[PARK_ITEMS];
    WAKE_STRESS Stress = { &Queue, Items, 0 };
    pthread_t Signal, Executor;
    int Round, Index, Done, Spins;

    for (Round = 0; Round < 200; Round++)
    {
        RetireFrees = 0;
        RetireWakeMaxRunning = 0;
        ExInitializeRetireQueue(&Queue, ParkOnceRoutine, ParkCancelFired, RetireJoin, RetireComplete, RetireFree);
        RtlZeroMemory(Items, sizeof(Items));
        for (Index = 0; Index < PARK_ITEMS; Index++)
        {
            InitializeListHead(&Items[Index].Link.Link);
            CHECK(ExInsertRetireQueue(&Queue, &Items[Index].Link));
        }
        CHECK(RunQueuedWorker());
        for (Index = 0; Index < PARK_ITEMS; Index++)
            CHECK(Items[Index].Link.State == ExRetireEntryParked);

        Stress.Stop = 0;
        CHECK(pthread_create(&Executor, NULL, WakeExecutorThread, &Stress) == 0);
        CHECK(pthread_create(&Signal, NULL, WakeSignalThread, &Stress) == 0);
        for (Spins = 0, Done = 0; Done < PARK_ITEMS && Spins < 1000000; Spins++)
        {
            if (!RunQueuedWorker())
                sched_yield();
            for (Index = 0, Done = 0; Index < PARK_ITEMS; Index++)
                Done += MI_ATOMIC_READ32(&Items[Index].Completions);
        }
        pthread_join(Signal, NULL);
        __atomic_store_n(&Stress.Stop, 1, __ATOMIC_SEQ_CST);
        pthread_join(Executor, NULL);
        while (RunQueuedWorker())
            ;
        for (Index = 0; Index < PARK_ITEMS; Index++)
            CHECK(Items[Index].Completions == 1 && Items[Index].Link.State == ExRetireEntryIdle);
        CHECK(RetireWakeMaxRunning == 1 && Queue.WakeQueued == ExRetireWakeIdle);
        ExFenceRetireQueue(&Queue);
        CHECK(ExDrainRetireQueue(&Queue) == 0 && ExSealRetireQueue(&Queue));
        ExDereferenceRetireQueue(&Queue);
        CHECK(RetireFrees == 1);
    }
}

static void
RetireWakeBeforeFence(void)
{
    EX_RETIRE_QUEUE Queue;
    PARK_ITEM Item;
    RETIRE_THREAD Fence = { NULL, NULL, 0, 0 };
    pthread_t FenceHandle;
    int Wait;

    RetireFrees = 0;
    ExInitializeRetireQueue(&Queue, ParkOnceRoutine, ParkCancelFired, RetireJoin, RetireComplete, RetireFree);
    RtlZeroMemory(&Item, sizeof(Item));
    InitializeListHead(&Item.Link.Link);
    CHECK(ExInsertRetireQueue(&Queue, &Item.Link));
    CHECK(RunQueuedWorker());
    CHECK(Item.Link.State == ExRetireEntryParked);

    ExSignalRetireWake(&Queue, &Item.Link);
    CHECK(Queue.WakeQueued == ExRetireWakeQueued && MI_ATOMIC_READ32(&RetireWorkQueued) == 1);
    Fence.Queue = &Queue;
    Fence.Done = 0;
    CHECK(pthread_create(&FenceHandle, NULL, RetireFenceThread, &Fence) == 0);
    for (Wait = 0; Wait < 50 && Item.Link.State != ExRetireEntryDrainOwned; Wait++)
        usleep(1000);
    usleep(20000);
    CHECK(!MI_ATOMIC_READ32(&Fence.Done) && Queue.WakeQueued == ExRetireWakeQueued);
    CHECK(RunQueuedWorker());
    pthread_join(FenceHandle, NULL);
    CHECK(Fence.Done && Queue.WakeQueued == ExRetireWakeIdle && Item.Link.State == ExRetireEntryDrainOwned);
    CHECK(ExDrainRetireQueue(&Queue) == 1);
    CHECK(Item.DrainRuns == 1 && Item.Completions == 0 && Item.Link.State == ExRetireEntryIdle);
    CHECK(ExSealRetireQueue(&Queue));
    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);
}

static EX_RETIRE_QUEUE *HookQueue;
static PARK_ITEM *HookSecond;

static VOID
FireSecondWakeWhileRunning(PWORK_QUEUE_ITEM Item)
{
    if (Item != &HookQueue->WorkItem || HookSecond == NULL || HookQueue->WakeQueued != ExRetireWakeRunning)
        return;
    ExSignalRetireWake(HookQueue, &HookSecond->Link);
    HookSecond = NULL;
}

static void
RetireWakeDuringWorker(void)
{
    EX_RETIRE_QUEUE Queue;
    PARK_ITEM Items[2];
    int Index;

    RetireFrees = 0;
    ExInitializeRetireQueue(&Queue, ParkOnceRoutine, ParkCancelFired, RetireJoin, RetireComplete, RetireFree);
    RtlZeroMemory(Items, sizeof(Items));
    for (Index = 0; Index < 2; Index++)
    {
        InitializeListHead(&Items[Index].Link.Link);
        CHECK(ExInsertRetireQueue(&Queue, &Items[Index].Link));
    }
    CHECK(RunQueuedWorker());
    CHECK(Items[0].Link.State == ExRetireEntryParked && Items[1].Link.State == ExRetireEntryParked);

    HookQueue = &Queue;
    HookSecond = &Items[1];
    RetireQueueHook = FireSecondWakeWhileRunning;
    ExSignalRetireWake(&Queue, &Items[0].Link);
    CHECK(RunQueuedWorker());
    RetireQueueHook = NULL;
    CHECK(HookSecond == NULL);
    while (RunQueuedWorker())
        ;
    CHECK(Items[0].Completions == 1 && Items[1].Completions == 1);
    CHECK(Items[1].Link.State == ExRetireEntryIdle && Queue.WakeQueued == ExRetireWakeIdle);
    ExFenceRetireQueue(&Queue);
    CHECK(ExDrainRetireQueue(&Queue) == 0 && ExSealRetireQueue(&Queue));
    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);
}

typedef struct _CHURN_ITEM
{
    EX_RETIRE_ENTRY Link;
    volatile LONG Attempts;
    volatile LONG Deferred;
    volatile LONG Completions;
    LONG ChurnRounds;
} CHURN_ITEM, *PCHURN_ITEM;

static VOID NTAPI
ChurnRoutine(PEX_RETIRE_QUEUE Queue, PEX_RETIRE_ENTRY Entry, BOOLEAN Draining)
{
    PCHURN_ITEM Item = CONTAINING_RECORD(Entry, CHURN_ITEM, Link);
    ULONG Attempt;

    CHECK(!Draining);
    for (Attempt = 0;; Attempt++)
    {
        if (Attempt == RETIRE_RETRY_LIMIT)
        {
            ExParkRetireEntry(Queue, Entry);
            ExSignalRetireWake(Queue, Entry);
            InterlockedIncrement(&Item->Deferred);
            return;
        }
        InterlockedIncrement(&Item->Attempts);
        if (Item->Deferred >= Item->ChurnRounds)
        {
            InterlockedIncrement(&Item->Completions);
            return;
        }
    }
}

static void
RetireBoundedRetry(void)
{
    EX_RETIRE_QUEUE Queue;
    CHURN_ITEM Item;

    RetireFrees = 0;
    ExInitializeRetireQueue(&Queue, ChurnRoutine, ParkCancelFired, RetireJoin, RetireComplete, RetireFree);
    RtlZeroMemory(&Item, sizeof(Item));
    InitializeListHead(&Item.Link.Link);
    Item.ChurnRounds = 3;
    CHECK(ExInsertRetireQueue(&Queue, &Item.Link));
    CHECK(RunQueuedWorker());
    CHECK(Queue.Outstanding == 0 && Item.Deferred == 1 && Item.Attempts == RETIRE_RETRY_LIMIT);
    CHECK(Item.Link.State == ExRetireEntryParked && Queue.WakeQueued == ExRetireWakeQueued);
    while (RunQueuedWorker())
        CHECK(Queue.Outstanding <= 1);
    CHECK(Item.Completions == 1 && Item.Deferred == 3 && Item.Link.State == ExRetireEntryIdle);
    CHECK(Item.Attempts == 3 * RETIRE_RETRY_LIMIT + 1);
    ExFenceRetireQueue(&Queue);
    CHECK(ExDrainRetireQueue(&Queue) == 0 && ExSealRetireQueue(&Queue));
    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);
}

typedef struct _POINT_PAUSE
{
    PVOID Queue;
    int Point;
    volatile LONG Armed;
    volatile LONG Arrived;
    volatile LONG Release;
} POINT_PAUSE;

static POINT_PAUSE PointPause;

static VOID
PausePointHook(PVOID Queue, int Point)
{
    if (Queue != PointPause.Queue || Point != PointPause.Point || !InterlockedExchange(&PointPause.Armed, 0))
        return;
    __atomic_store_n(&PointPause.Arrived, 1, __ATOMIC_SEQ_CST);
    while (!MI_ATOMIC_READ32(&PointPause.Release))
        sched_yield();
}

static void
ArmPoint(PVOID Queue, int Point)
{
    PointPause.Queue = Queue;
    PointPause.Point = Point;
    PointPause.Arrived = 0;
    PointPause.Release = 0;
    __atomic_store_n(&PointPause.Armed, 1, __ATOMIC_SEQ_CST);
    RetirePointHook = PausePointHook;
}

static void
WaitPoint(void)
{
    while (!MI_ATOMIC_READ32(&PointPause.Arrived))
        sched_yield();
}

static void
ReleasePoint(void)
{
    __atomic_store_n(&PointPause.Release, 1, __ATOMIC_SEQ_CST);
}

static void *
RunOneWorkerThread(void *Parameter)
{
    (void)Parameter;
    MiHostIrql = PASSIVE_LEVEL;
    CHECK(RunQueuedWorker());
    return NULL;
}

static void
ParkTwo(EX_RETIRE_QUEUE *Queue, PARK_ITEM Items[2])
{
    int Index;

    ExInitializeRetireQueue(Queue, ParkOnceRoutine, ParkCancelFired, RetireJoin, RetireComplete, RetireFree);
    RtlZeroMemory(Items, 2 * sizeof(PARK_ITEM));
    for (Index = 0; Index < 2; Index++)
    {
        InitializeListHead(&Items[Index].Link.Link);
        CHECK(ExInsertRetireQueue(Queue, &Items[Index].Link));
    }
    CHECK(RunQueuedWorker());
    CHECK(Items[0].Link.State == ExRetireEntryParked && Items[1].Link.State == ExRetireEntryParked);
}

static void
FinishTwo(EX_RETIRE_QUEUE *Queue)
{
    CHECK(ExDrainRetireQueue(Queue) >= 0);
    CHECK(ExSealRetireQueue(Queue));
    ExDereferenceRetireQueue(Queue);
    CHECK(RetireFrees == 1);
    RetirePointHook = NULL;
}

static void
RetireFenceWhileWakeDequeued(void)
{
    EX_RETIRE_QUEUE Queue;
    PARK_ITEM Items[2];
    RETIRE_THREAD Fence = { NULL, NULL, 0, 0 };
    pthread_t Worker, FenceHandle;

    RetireFrees = 0;
    ParkTwo(&Queue, Items);
    ExSignalRetireWake(&Queue, &Items[0].Link);
    ArmPoint(&Queue, 1);
    CHECK(pthread_create(&Worker, NULL, RunOneWorkerThread, NULL) == 0);
    WaitPoint();
    Fence.Queue = &Queue;
    CHECK(pthread_create(&FenceHandle, NULL, RetireFenceThread, &Fence) == 0);
    usleep(20000);
    CHECK(!MI_ATOMIC_READ32(&Fence.Done));
    ReleasePoint();
    pthread_join(Worker, NULL);
    pthread_join(FenceHandle, NULL);
    CHECK(Fence.Done && Queue.WakeQueued == ExRetireWakeIdle);
    CHECK(Items[0].Link.State == ExRetireEntryDrainOwned && Items[1].Link.State == ExRetireEntryDrainOwned);
    CHECK(ExDrainRetireQueue(&Queue) == 2 && Items[0].DrainRuns == 1 && Items[1].DrainRuns == 1);
    FinishTwo(&Queue);
}

static void
RetireWakeAtIdleTransition(void)
{
    EX_RETIRE_QUEUE Queue;
    PARK_ITEM Items[2];
    pthread_t Worker;

    RetireFrees = 0;
    ParkTwo(&Queue, Items);
    ExSignalRetireWake(&Queue, &Items[0].Link);
    ArmPoint(&Queue, 2);
    CHECK(pthread_create(&Worker, NULL, RunOneWorkerThread, NULL) == 0);
    WaitPoint();
    CHECK(Queue.WakeQueued == ExRetireWakeRunning && Items[0].Link.State == ExRetireEntryRunnable);
    ExSignalRetireWake(&Queue, &Items[1].Link);
    CHECK(Queue.WakeQueued == ExRetireWakeRerun);
    ReleasePoint();
    pthread_join(Worker, NULL);
    CHECK(Queue.WakeQueued == ExRetireWakeIdle && Items[1].Link.State == ExRetireEntryRunnable);
    while (RunQueuedWorker())
        ;
    CHECK(Items[0].Completions == 1 && Items[1].Completions == 1);
    ExFenceRetireQueue(&Queue);
    FinishTwo(&Queue);
}

typedef struct _SIGNAL_THREAD
{
    EX_RETIRE_QUEUE *Queue;
    PEX_RETIRE_ENTRY Entry;
} SIGNAL_THREAD;

static void *
LockedSignalThread(void *Parameter)
{
    SIGNAL_THREAD *Signal = Parameter;

    MiHostIrql = PASSIVE_LEVEL;
    pthread_mutex_lock(&RetireFakeMmLock);
    ExSignalRetireWake(Signal->Queue, Signal->Entry);
    pthread_mutex_unlock(&RetireFakeMmLock);
    return NULL;
}

static void
RetireCallbackBetweenAtomics(void)
{
    EX_RETIRE_QUEUE Queue;
    PARK_ITEM Items[2];
    SIGNAL_THREAD Signal = { &Queue, NULL };
    RETIRE_THREAD Fence = { NULL, NULL, 0, 0 };
    pthread_t Callback, FenceHandle;

    RetireFrees = 0;
    RetireJoinSession = NULL;
    ParkTwo(&Queue, Items);
    ExSignalRetireWake(&Queue, &Items[0].Link);
    ArmPoint(&Queue, 3);
    Signal.Entry = &Items[1].Link;
    CHECK(pthread_create(&Callback, NULL, LockedSignalThread, &Signal) == 0);
    WaitPoint();
    CHECK(Items[1].Link.WakeFired && Queue.WakeQueued == ExRetireWakeQueued);
    CHECK(RunQueuedWorker());
    CHECK(Items[0].Link.State == ExRetireEntryRunnable && Items[1].Link.State == ExRetireEntryRunnable);
    CHECK(Queue.WakeQueued == ExRetireWakeIdle);
    while (RunQueuedWorker())
        ;
    CHECK(Items[0].Completions == 1 && Items[1].Completions == 1);
    Fence.Queue = &Queue;
    CHECK(pthread_create(&FenceHandle, NULL, RetireFenceThread, &Fence) == 0);
    usleep(20000);
    CHECK(!MI_ATOMIC_READ32(&Fence.Done));
    ReleasePoint();
    pthread_join(Callback, NULL);
    CHECK(Queue.WakeQueued == ExRetireWakeQueued);
    while (!MI_ATOMIC_READ32(&Fence.Done))
    {
        if (!RunQueuedWorker())
            sched_yield();
    }
    pthread_join(FenceHandle, NULL);
    CHECK(Queue.WakeQueued == ExRetireWakeIdle && ExSealRetireQueue(&Queue));
    CHECK(MI_ATOMIC_READ32(&RetireWorkQueued) == 0 && Items[1].Link.State == ExRetireEntryIdle);
    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);
    RetirePointHook = NULL;
}

static volatile LONG HeapFrees;

static VOID NTAPI
FreeOnComplete(PEX_RETIRE_QUEUE Queue, PEX_RETIRE_ENTRY Entry)
{
    PPARK_ITEM Item = CONTAINING_RECORD(Entry, PARK_ITEM, Link);

    (void)Queue;
    CHECK(Entry->State == ExRetireEntryIdle);
    memset(Item, 0xA5, sizeof(*Item));
    free(Item);
    InterlockedIncrement(&HeapFrees);
}

static void
RetireCompleteFreesEntry(void)
{
    EX_RETIRE_QUEUE Queue;
    PPARK_ITEM Items[3];
    int Index;

    RetireFrees = 0;
    HeapFrees = 0;
    ExInitializeRetireQueue(&Queue, ParkOnceRoutine, ParkCancelFired, RetireJoin, FreeOnComplete, RetireFree);
    for (Index = 0; Index < 3; Index++)
    {
        Items[Index] = calloc(1, sizeof(PARK_ITEM));
        InitializeListHead(&Items[Index]->Link.Link);
        CHECK(ExInsertRetireQueue(&Queue, &Items[Index]->Link));
    }
    CHECK(RunQueuedWorker());
    ExSignalRetireWake(&Queue, &Items[0]->Link);
    while (RunQueuedWorker())
        ;
    CHECK(HeapFrees == 1);
    ExFenceRetireQueue(&Queue);
    CHECK(ExDrainRetireQueue(&Queue) == 2 && HeapFrees == 3);
    CHECK(ExSealRetireQueue(&Queue));
    ExDereferenceRetireQueue(&Queue);
    CHECK(RetireFrees == 1);
}

void
TestRetire(void)
{
    TEST_WORLD World;

    WorldCreate(&World, 256, 1, 1024);
    MiSessionTestSystem = &World.System;
    RetireFenceMidItem();
    RetireParkWakeAndGaps();
    RetireProducerDuringDrain();
    RetireEndingWhileParked();
    RetireWakeBeforeFence();
    RetireWakeDuringWorker();
    RetireBoundedRetry();
    RetireFenceWhileWakeDequeued();
    RetireWakeAtIdleTransition();
    RetireCallbackBetweenAtomics();
    RetireCompleteFreesEntry();
    RetireWakeIdleRace();
    MiSessionTestSystem = NULL;
    WorldDestroy(&World);
}
