# PROJECT:     LiberNT host-native tests
# LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
# PURPOSE:     Owner retirement queues: one scheduled worker, transfer fence, drain, generation wait and queue lifetime under forced schedules
# COPYRIGHT:   Copyright 2026 Emrul Islam <emrul@emrul.com>
import argparse
import pathlib
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument('--root', required=True)
parser.add_argument('--cc', required=True)
args = parser.parse_args()
root = pathlib.Path(args.root)
source = (root / 'ntos/ex/exretire.c').read_text()
source = source[source.index('#include <debug.h>') + len('#include <debug.h>'):]
header = (root / 'ntos/include/internal/ex.h').read_text()
start = header.index('typedef struct _EX_RETIRE_QUEUE *PEX_RETIRE_QUEUE;')
end = header.index(';', header.index('ExSealRetireQueue(', start)) + 1
declarations = header[start:end] + '\n'

fixture = r'''
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define VOID void
#define NTAPI
#define _In_
#define _Out_
#define _Inout_
#define TRUE 1
#define FALSE 0
#define PASSIVE_LEVEL 0
#define DISPATCH_LEVEL 2
#define IO_NO_INCREMENT 0
#define ReadAcquire(p) __atomic_load_n((p), __ATOMIC_ACQUIRE)
#define CHECK(x) do { if (!(x)) { printf("%s:%d: %s failed\n", Scenario, __LINE__, #x); exit(1); } } while (0)
#define ASSERT(x) CHECK(x)
#define PAGED_CODE() CHECK(Irql == PASSIVE_LEVEL)
typedef unsigned char BOOLEAN, UCHAR, KIRQL;
typedef uint32_t ULONG;
typedef int32_t LONG;
typedef void *PVOID;
typedef KIRQL *PKIRQL;
typedef struct _LIST_ENTRY { struct _LIST_ENTRY *Flink, *Blink; } LIST_ENTRY, *PLIST_ENTRY;
typedef pthread_mutex_t KSPIN_LOCK;
typedef struct { pthread_mutex_t Mutex; pthread_cond_t Cond; int Signaled; } KEVENT;
typedef enum { NotificationEvent } EVENT_TYPE;
typedef enum { DelayedWorkQueue } WORK_QUEUE_TYPE;
typedef void (*PWORKER_THREAD_ROUTINE)(PVOID);
typedef struct { LIST_ENTRY List; PWORKER_THREAD_ROUTINE WorkerRoutine; PVOID Parameter; } WORK_QUEUE_ITEM;
enum { Executive, KernelMode };
static const char *Scenario = "setup";
static __thread KIRQL Irql;
static int WorkItemQueued, WorkItemsQueuedTotal;
static WORK_QUEUE_ITEM *QueuedItem;

static KIRQL KeGetCurrentIrql(void) { return Irql; }
static void KeInitializeSpinLock(KSPIN_LOCK *Lock) { pthread_mutex_init(Lock, NULL); }
static void KeAcquireSpinLock(KSPIN_LOCK *Lock, PKIRQL Old) { CHECK(Irql <= DISPATCH_LEVEL); pthread_mutex_lock(Lock); *Old = Irql; Irql = DISPATCH_LEVEL; }
static void KeReleaseSpinLock(KSPIN_LOCK *Lock, KIRQL Old) { CHECK(Irql == DISPATCH_LEVEL); Irql = Old; pthread_mutex_unlock(Lock); }
static void KeInitializeEvent(KEVENT *Event, EVENT_TYPE Type, BOOLEAN State) { (void)Type; pthread_mutex_init(&Event->Mutex, NULL); pthread_cond_init(&Event->Cond, NULL); Event->Signaled = State; }
static LONG KeSetEvent(KEVENT *Event, LONG Increment, BOOLEAN Wait) { (void)Increment; (void)Wait; pthread_mutex_lock(&Event->Mutex); Event->Signaled = 1; pthread_cond_broadcast(&Event->Cond); pthread_mutex_unlock(&Event->Mutex); return 0; }
static void KeClearEvent(KEVENT *Event) { pthread_mutex_lock(&Event->Mutex); Event->Signaled = 0; pthread_mutex_unlock(&Event->Mutex); }
static LONG KeWaitForSingleObject(KEVENT *Event, int Reason, int Mode, BOOLEAN Alertable, PVOID Timeout)
{
    (void)Reason; (void)Mode; (void)Alertable; (void)Timeout;
    CHECK(Irql == PASSIVE_LEVEL);
    pthread_mutex_lock(&Event->Mutex);
    while (!Event->Signaled) pthread_cond_wait(&Event->Cond, &Event->Mutex);
    pthread_mutex_unlock(&Event->Mutex);
    return 0;
}
static void ExInitializeWorkItem(WORK_QUEUE_ITEM *Item, PWORKER_THREAD_ROUTINE Routine, PVOID Parameter) { Item->WorkerRoutine = Routine; Item->Parameter = Parameter; }
static void ExQueueWorkItem(WORK_QUEUE_ITEM *Item, WORK_QUEUE_TYPE Type)
{
    (void)Type;
    CHECK(__atomic_exchange_n(&WorkItemQueued, 1, __ATOMIC_SEQ_CST) == 0);
    __atomic_add_fetch(&WorkItemsQueuedTotal, 1, __ATOMIC_SEQ_CST);
    QueuedItem = Item;
}
static void RtlZeroMemory(PVOID Buffer, size_t Length) { memset(Buffer, 0, Length); }
static LONG InterlockedIncrement(volatile LONG *Value) { return __atomic_add_fetch(Value, 1, __ATOMIC_SEQ_CST); }
static LONG InterlockedDecrement(volatile LONG *Value) { return __atomic_sub_fetch(Value, 1, __ATOMIC_SEQ_CST); }
static void InitializeListHead(PLIST_ENTRY Head) { Head->Flink = Head->Blink = Head; }
static BOOLEAN IsListEmpty(PLIST_ENTRY Head) { return Head->Flink == Head; }
static void InsertTailList(PLIST_ENTRY Head, PLIST_ENTRY Entry) { Entry->Flink = Head; Entry->Blink = Head->Blink; Head->Blink->Flink = Entry; Head->Blink = Entry; }
static PLIST_ENTRY RemoveHeadList(PLIST_ENTRY Head) { PLIST_ENTRY Entry = Head->Flink; Head->Flink = Entry->Flink; Entry->Flink->Blink = Head; return Entry; }
static void RemoveEntryList(PLIST_ENTRY Entry) { Entry->Blink->Flink = Entry->Flink; Entry->Flink->Blink = Entry->Blink; }
static LONG InterlockedExchange(volatile LONG *Value, LONG New) { return __atomic_exchange_n(Value, New, __ATOMIC_SEQ_CST); }
static LONG InterlockedCompareExchange(volatile LONG *Value, LONG New, LONG Comparand) { __atomic_compare_exchange_n(Value, &Comparand, New, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); return Comparand; }
#define CONTAINING_RECORD(a, t, f) ((t *)((char *)(a) - offsetof(t, f)))
typedef KSPIN_LOCK *PKSPIN_LOCK;
typedef BOOLEAN *PBOOLEAN;
@DECLARATIONS@
VOID NTAPI ExDereferenceRetireQueue(PEX_RETIRE_QUEUE Queue);
@SOURCE@
typedef struct { EX_RETIRE_ENTRY Link; int Id; int Freed; int Pause; int Nested; } TEST_ENTRY;
static EX_RETIRE_QUEUE Queue;
static TEST_ENTRY Entries[8];
static int Order[16], OrderCount, QueueFrees, Paused, Resume;
static pthread_mutex_t GateMutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t GateCond = PTHREAD_COND_INITIALIZER;

static void NTAPI Retire(PEX_RETIRE_QUEUE Q, PEX_RETIRE_ENTRY Link, BOOLEAN Draining)
{
    (void)Draining;
    TEST_ENTRY *Entry = CONTAINING_RECORD(Link, TEST_ENTRY, Link);
    CHECK(Q == &Queue);
    CHECK(Irql == PASSIVE_LEVEL);
    CHECK(Q->References > 0);
    CHECK(Entry->Freed == 0);
    if (Entry->Pause)
    {
        pthread_mutex_lock(&GateMutex);
        Paused = Entry->Id;
        pthread_cond_broadcast(&GateCond);
        while (Resume != Entry->Id) pthread_cond_wait(&GateCond, &GateMutex);
        pthread_mutex_unlock(&GateMutex);
    }
    if (Entry->Nested) ExInsertRetireQueue(Q, &Entries[Entry->Nested].Link);
    Entry->Freed++;
    Order[OrderCount++] = Entry->Id;
}

static BOOLEAN NTAPI CancelPark(PEX_RETIRE_QUEUE Q, PEX_RETIRE_ENTRY Link) { (void)Q; (void)Link; CHECK(0); return FALSE; }

static void NTAPI JoinQueue(PEX_RETIRE_QUEUE Q) { (void)Q; }
static void NTAPI CompleteEntry(PEX_RETIRE_QUEUE Q, PEX_RETIRE_ENTRY E) { (void)Q; (void)E; }

static void NTAPI FreeQueue(PEX_RETIRE_QUEUE Q)
{
    CHECK(Q == &Queue);
    CHECK(Q->References == 0);
    QueueFrees++;
}

static void Reset(const char *Name)
{
    int i;
    Scenario = Name;
    WorkItemQueued = WorkItemsQueuedTotal = OrderCount = QueueFrees = Paused = Resume = 0;
    QueuedItem = NULL;
    memset(Entries, 0, sizeof(Entries));
    for (i = 0; i < 8; i++) Entries[i].Id = i;
    ExInitializeRetireQueue(&Queue, Retire, CancelPark, JoinQueue, CompleteEntry, FreeQueue);
}

static void *WorkerThread(void *Unused)
{
    WORK_QUEUE_ITEM *Item;
    (void)Unused;
    Irql = PASSIVE_LEVEL;
    Item = QueuedItem;
    CHECK(Item != NULL);
    __atomic_store_n(&WorkItemQueued, 0, __ATOMIC_SEQ_CST);
    Item->WorkerRoutine(Item->Parameter);
    return NULL;
}

static pthread_t StartWorker(void)
{
    pthread_t Thread;
    CHECK(WorkItemQueued == 1);
    pthread_create(&Thread, NULL, WorkerThread, NULL);
    return Thread;
}

static void RunWorker(void) { pthread_join(StartWorker(), NULL); }

static int FenceDone;
static void *FenceThread(void *Unused) { (void)Unused; Irql = PASSIVE_LEVEL; ExFenceRetireQueue(&Queue); __atomic_store_n(&FenceDone, 1, __ATOMIC_SEQ_CST); return NULL; }

static ULONG WaitSeen;
static int WaitDone;
static void *GenerationThread(void *Unused) { (void)Unused; Irql = PASSIVE_LEVEL; ExWaitRetireQueueGeneration(&Queue, WaitSeen); __atomic_store_n(&WaitDone, 1, __ATOMIC_SEQ_CST); return NULL; }

static void WaitPaused(int Id)
{
    pthread_mutex_lock(&GateMutex);
    while (Paused != Id) pthread_cond_wait(&GateCond, &GateMutex);
    pthread_mutex_unlock(&GateMutex);
}

static void ResumeEntry(int Id)
{
    pthread_mutex_lock(&GateMutex);
    Resume = Id;
    pthread_cond_broadcast(&GateCond);
    pthread_mutex_unlock(&GateMutex);
}

static void Settle(void) { usleep(50000); }

static void Idle(void)
{
    CHECK(Queue.Outstanding == 0);
    CHECK(!Queue.Scheduled && !Queue.Running);
    CHECK(IsListEmpty(&Queue.List));
    CHECK(Queue.References == 1);
}

int main(void)
{
    pthread_t Fence, Worker, Waiter;

    Reset("one-worker");
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    ExInsertRetireQueue(&Queue, &Entries[2].Link);
    CHECK(WorkItemsQueuedTotal == 1);
    CHECK(Queue.Scheduled && Queue.Outstanding == 1);
    CHECK(Queue.References == 4);
    RunWorker();
    CHECK(OrderCount == 2 && Order[0] == 1 && Order[1] == 2);
    CHECK(Entries[1].Freed == 1 && Entries[2].Freed == 1);
    Idle();
    ExInsertRetireQueue(&Queue, &Entries[3].Link);
    CHECK(WorkItemsQueuedTotal == 2);
    RunWorker();
    Idle();

    Reset("nested-in-worker");
    Entries[1].Nested = 2;
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    RunWorker();
    CHECK(WorkItemsQueuedTotal == 1);
    CHECK(OrderCount == 2 && Order[0] == 1 && Order[1] == 2);
    Idle();

    Reset("fence-idle");
    ExFenceRetireQueue(&Queue);
    CHECK(Queue.Draining);
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    CHECK(WorkItemsQueuedTotal == 0);
    CHECK(ExDrainRetireQueue(&Queue) == 1);
    CHECK(Entries[1].Freed == 1);
    Idle();

    Reset("queued-before-start");
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    FenceDone = 0;
    pthread_create(&Fence, NULL, FenceThread, NULL);
    Settle();
    CHECK(!FenceDone);
    CHECK(Queue.TransferRequested);
    RunWorker();
    pthread_join(Fence, NULL);
    CHECK(FenceDone);
    CHECK(OrderCount == 0);
    CHECK(Queue.Outstanding == 0 && !Queue.Scheduled && !Queue.Running);
    CHECK(ExDrainRetireQueue(&Queue) == 1);
    CHECK(Entries[1].Freed == 1);
    Idle();

    Reset("worker-parks-during-transfer");
    Entries[1].Pause = 1;
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    ExInsertRetireQueue(&Queue, &Entries[2].Link);
    Worker = StartWorker();
    WaitPaused(1);
    FenceDone = 0;
    pthread_create(&Fence, NULL, FenceThread, NULL);
    Settle();
    CHECK(!FenceDone);
    CHECK(Entries[1].Freed == 0);
    ResumeEntry(1);
    pthread_join(Fence, NULL);
    CHECK(Entries[1].Freed == 1);
    CHECK(Entries[2].Freed == 0);
    pthread_join(Worker, NULL);
    CHECK(WorkItemsQueuedTotal == 1);
    CHECK(ExDrainRetireQueue(&Queue) == 1);
    CHECK(Entries[2].Freed == 1);
    Idle();

    Reset("nested-in-drain");
    Entries[1].Nested = 2;
    Entries[2].Nested = 3;
    ExFenceRetireQueue(&Queue);
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    CHECK(ExDrainRetireQueue(&Queue) == 3);
    CHECK(OrderCount == 3 && Order[0] == 1 && Order[1] == 2 && Order[2] == 3);
    CHECK(WorkItemsQueuedTotal == 0);
    Idle();

    Reset("generation-wait");
    WaitSeen = ExQueryRetireQueueGeneration(&Queue);
    WaitDone = 0;
    pthread_create(&Waiter, NULL, GenerationThread, NULL);
    Settle();
    CHECK(!WaitDone);
    ExFenceRetireQueue(&Queue);
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    pthread_join(Waiter, NULL);
    CHECK(WaitDone);
    CHECK(ExDrainRetireQueue(&Queue) == 1);
    Idle();

    Reset("generation-no-lost-wake");
    WaitSeen = ExQueryRetireQueueGeneration(&Queue);
    ExFenceRetireQueue(&Queue);
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    WaitDone = 0;
    pthread_create(&Waiter, NULL, GenerationThread, NULL);
    pthread_join(Waiter, NULL);
    CHECK(WaitDone);
    CHECK(ExDrainRetireQueue(&Queue) == 1);
    Idle();

    Reset("queue-outlives-owner");
    Entries[2].Pause = 1;
    ExInsertRetireQueue(&Queue, &Entries[1].Link);
    ExInsertRetireQueue(&Queue, &Entries[2].Link);
    ExDereferenceRetireQueue(&Queue);
    CHECK(QueueFrees == 0);
    Worker = StartWorker();
    WaitPaused(2);
    CHECK(Entries[1].Freed == 1);
    CHECK(QueueFrees == 0);
    CHECK(Queue.References == 2);
    ResumeEntry(2);
    pthread_join(Worker, NULL);
    CHECK(Entries[2].Freed == 1);
    CHECK(QueueFrees == 1);
    CHECK(Queue.References == 0);

    printf("ex retire queue: 9 scenarios passed\n");
    return 0;
}
'''

fixture = fixture.replace('@DECLARATIONS@', declarations).replace('@SOURCE@', source)
with tempfile.TemporaryDirectory() as directory:
    c_file = pathlib.Path(directory) / 'retire.c'
    binary = pathlib.Path(directory) / 'retire'
    c_file.write_text(fixture)
    subprocess.run([args.cc, '-std=gnu11', '-Wall', '-Werror', '-Wno-unused-function', '-pthread',
                    str(c_file), '-o', str(binary)], check=True)
    subprocess.run([str(binary)], check=True, timeout=60)
