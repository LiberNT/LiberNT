/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     FLS callbacks that wait for other threads and free indexes other threads use
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "sdk/lib/rtl/rtl.h"
#include <hosttsan.h>

static PTEB HostCurrentTeb(VOID);
#undef NtCurrentTeb
#define NtCurrentTeb() HostCurrentTeb()

#include "sdk/lib/rtl/fls.c"
#include <hostcheck.h>
#include <pthread.h>

typedef struct _THREAD
{
    TEB Teb;
    PEB Peb;
    pthread_t Handle;
    void (*Run)(void);
    unsigned long Sleeps;
    unsigned long SleepsAtWake;
    int RunsAfter;
    BOOLEAN Blocked;
    BOOLEAN Queued;
    BOOLEAN Done;
} THREAD;

enum { MAIN, T1, T2, T3, T4, THREADS };

/* A thread waits only until the next Change, so when all threads wait nothing can wake them */
static pthread_mutex_t Mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t Changed = PTHREAD_COND_INITIALIZER;
static unsigned long Changes, Asleep, Live = 1;
static THREAD Threads[THREADS];
static __thread THREAD *Current;
static THREAD *ShutdownThread;
static const char *Case;

static int Calls[THREADS], Returns[THREADS];
static BOOLEAN Released[THREADS + 1];
static ULONG Indexes[THREADS];
static NTSTATUS Outer[THREADS], Inner[THREADS];

#define STATUS_NOT_SET 1

#define CHECK(Condition) HOST_CHECK_MSG(Condition, "%s", Case)

static void AwaitChange(void)
{
    unsigned long Seen = Changes;

    if (++Asleep == Live)
    {
        fprintf(stderr, "FAIL %s: all threads wait for each other\n", Case);
        _Exit(1);
    }
    while (Seen == Changes)
        pthread_cond_wait(&Changed, &Mutex);
}

static void Change(void)
{
    Changes++;
    Asleep = 0;
    pthread_cond_broadcast(&Changed);
}

static PTEB HostCurrentTeb(VOID)
{
    return &Current->Teb;
}

PVOID NTAPI RtlAllocateHeap(PVOID Heap, ULONG Flags, SIZE_T Size)
{
    PVOID Memory = malloc(Size);

    if (Memory)
        memset(Memory, (Flags & HEAP_ZERO_MEMORY) ? 0 : 0xA5, Size);
    return Memory;
}

LOGICAL NTAPI RtlFreeHeap(PVOID Heap, ULONG Flags, PVOID Memory)
{
    free(Memory);
    return TRUE;
}

BOOLEAN NTAPI RtlpWaitCouldDeadlock(VOID)
{
    return ShutdownThread == Current;
}

static void Acquire(PRTL_CRITICAL_SECTION Lock)
{
    HANDLE Self = Current->Teb.ClientId.UniqueThread;

    while (Lock->OwningThread && Lock->OwningThread != Self)
    {
        Current->Queued = TRUE;
        Change();
        AwaitChange();
    }
    Current->Queued = FALSE;
    Lock->OwningThread = Self;
    Lock->RecursionCount++;
}

static void Drop(PRTL_CRITICAL_SECTION Lock)
{
    ASSERT(Lock->OwningThread == Current->Teb.ClientId.UniqueThread);
    if (--Lock->RecursionCount)
        return;
    Lock->OwningThread = NULL;
    Change();
}

NTSTATUS NTAPI RtlEnterCriticalSection(PRTL_CRITICAL_SECTION Lock)
{
    pthread_mutex_lock(&Mutex);
    Acquire(Lock);
    pthread_mutex_unlock(&Mutex);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlLeaveCriticalSection(PRTL_CRITICAL_SECTION Lock)
{
    pthread_mutex_lock(&Mutex);
    Drop(Lock);
    pthread_mutex_unlock(&Mutex);
    return STATUS_SUCCESS;
}

NTSTATUS NTAPI RtlSleepConditionVariableCS(PRTL_CONDITION_VARIABLE Variable, PRTL_CRITICAL_SECTION Lock, PLARGE_INTEGER TimeOut)
{
    PVOID Wakes = Variable->Ptr;
    THREAD *First;

    ASSERT(!TimeOut && Lock->RecursionCount == 1);
    pthread_mutex_lock(&Mutex);
    Current->Blocked = TRUE;
    Current->Sleeps++;
    Drop(Lock);
    while (Wakes == Variable->Ptr)
        AwaitChange();
    if (Current->RunsAfter)
    {
        First = &Threads[Current->RunsAfter];
        while (First->Sleeps == First->SleepsAtWake && !First->Done)
            AwaitChange();
    }
    Acquire(Lock);
    pthread_mutex_unlock(&Mutex);
    return STATUS_SUCCESS;
}

VOID NTAPI RtlWakeAllConditionVariable(PRTL_CONDITION_VARIABLE Variable)
{
    int i;

    pthread_mutex_lock(&Mutex);
    for (i = 0; i < THREADS; i++)
    {
        Threads[i].SleepsAtWake = Threads[i].Sleeps;
        Threads[i].Blocked = FALSE;
    }
    Variable->Ptr = (PUCHAR)Variable->Ptr + 1;
    Change();
    pthread_mutex_unlock(&Mutex);
}

static void Finish(void)
{
    RtlProcessFlsData(Current->Teb.FlsData, 1);
    RtlProcessFlsData(Current->Teb.FlsData, 2);
    pthread_mutex_lock(&Mutex);
    Current->Done = TRUE;
    Live--;
    Change();
    pthread_mutex_unlock(&Mutex);
}

static void *Start(void *Parameter)
{
    Current = Parameter;
    Current->Run();
    Finish();
    return NULL;
}

static void Create(int Thread, void (*Run)(void))
{
    memset(&Threads[Thread], 0, sizeof(Threads[Thread]));
    Threads[Thread].Teb.ClientId.UniqueThread = &Threads[Thread];
    Threads[Thread].Teb.ProcessEnvironmentBlock = &Threads[Thread].Peb;
    Threads[Thread].Run = Run;
    pthread_mutex_lock(&Mutex);
    Live++;
    pthread_mutex_unlock(&Mutex);
    if (pthread_create(&Threads[Thread].Handle, NULL, Start, &Threads[Thread]))
        abort();
}

static void Join(int Thread)
{
    pthread_mutex_lock(&Mutex);
    while (!Threads[Thread].Done)
        AwaitChange();
    pthread_mutex_unlock(&Mutex);
    pthread_join(Threads[Thread].Handle, NULL);
}

static BOOLEAN AwaitStop(int Thread, BOOLEAN OrQueued)
{
    BOOLEAN Stopped;

    pthread_mutex_lock(&Mutex);
    while (!Threads[Thread].Blocked && !(OrQueued && Threads[Thread].Queued) && !Threads[Thread].Done)
        AwaitChange();
    Stopped = !Threads[Thread].Done;
    pthread_mutex_unlock(&Mutex);
    return Stopped;
}

static BOOLEAN AwaitBlocked(int Thread)
{
    return AwaitStop(Thread, FALSE);
}

/* Code that holds the lock during callbacks queues here. Unreliable while other threads use FLS. */
static BOOLEAN AwaitBlockedOrQueued(int Thread)
{
    return AwaitStop(Thread, TRUE);
}

static void Release(int Thread)
{
    pthread_mutex_lock(&Mutex);
    Released[Thread] = TRUE;
    Change();
    pthread_mutex_unlock(&Mutex);
}

static void AwaitRelease(int Thread)
{
    pthread_mutex_lock(&Mutex);
    while (!Released[Thread])
        AwaitChange();
    pthread_mutex_unlock(&Mutex);
}

static int Self(void)
{
    return (int)(Current - Threads);
}

static int Count(int *Counter)
{
    return __atomic_add_fetch(Counter, 1, __ATOMIC_SEQ_CST);
}

static int Read(int *Counter)
{
    return __atomic_load_n(Counter, __ATOMIC_SEQ_CST);
}

static BOOLEAN IsClear(ULONG Index)
{
    ULONG IndexInChunk, ChunkIndex = RtlpFlsChunkIndexFromIndex(Index, &IndexInChunk);
    PFLS_CALLBACK Slot;
    BOOLEAN Clear;

    RtlEnterCriticalSection(&RtlpFlsLock);
    Slot = &RtlpFlsData.FlsCallbackChunks[ChunkIndex]->Callbacks[IndexInChunk];
    Clear = !Slot->Callback && !Slot->Unknown;
    RtlLeaveCriticalSection(&RtlpFlsLock);
    return Clear;
}

static void Allocate(int Thread, PFLS_CALLBACK_FUNCTION Callback)
{
    CHECK(RtlFlsAlloc(Callback, &Indexes[Thread]) == STATUS_SUCCESS);
}

static void FreeOwnIndex(void)
{
    int Thread = Self();

    CHECK(RtlFlsSetValue(Indexes[Thread], &Indexes[Thread]) == STATUS_SUCCESS);
    Outer[Thread] = RtlFlsFree(Indexes[Thread]);
}

static void FreeOwnIndexOnly(void)
{
    int Thread = Self();

    Outer[Thread] = RtlFlsFree(Indexes[Thread]);
}

static void SetOwnIndex(void)
{
    int Thread = Self();

    CHECK(RtlFlsSetValue(Indexes[Thread], &Indexes[Thread]) == STATUS_SUCCESS);
}

static void UseOtherIndex(void)
{
    ULONG Index;

    CHECK(RtlFlsAlloc(NULL, &Index) == STATUS_SUCCESS);
    CHECK(RtlFlsSetValue(Index, &Index) == STATUS_SUCCESS);
    CHECK(RtlFlsFree(Index) == STATUS_SUCCESS);
}

static VOID NTAPI CountCall(PVOID Data)
{
    Count(&Calls[(ULONG *)Data - Indexes]);
}

static VOID NTAPI JoinWorker(PVOID Data)
{
    (void)Data;
    Create(T3, UseOtherIndex);
    Join(T3);
    Count(&Calls[T1]);
}

static void TestJoinInFree(void)
{
    Allocate(T1, JoinWorker);
    Create(T1, FreeOwnIndex);
    Join(T1);
    CHECK(Outer[T1] == STATUS_SUCCESS);
    CHECK(Calls[T1] == 1);
    CHECK(IsClear(Indexes[T1]));
}

static void TestJoinInExit(void)
{
    Allocate(T1, JoinWorker);
    Create(T1, SetOwnIndex);
    Join(T1);
    CHECK(Calls[T1] == 1);
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
    CHECK(Calls[T1] == 1);
}

static void (*RingRun)(void);
static int RingSize;

static VOID NTAPI FreeNext(PVOID Data)
{
    int Owner = (int)((ULONG *)Data - Indexes), Thread = Self(), Next = Thread == RingSize ? T1 : Thread + 1;

    Count(&Calls[Owner]);
    if (Owner == Thread)
    {
        if (Next != T1)
        {
            Create(Next, RingRun);
            CHECK(AwaitBlockedOrQueued(Next));
        }
        Inner[Thread] = RtlFlsFree(Indexes[Next]);
    }
    Count(&Returns[Owner]);
}

static void TestRing(int Size, void (*Run)(void))
{
    int Thread, Successes = 0;

    RingRun = Run;
    RingSize = Size;
    for (Thread = T1; Thread <= Size; Thread++)
    {
        Allocate(Thread, FreeNext);
        if (Run == FreeOwnIndexOnly)
            CHECK(RtlFlsSetValue(Indexes[Thread], &Indexes[Thread]) == STATUS_SUCCESS);
    }
    Create(T1, Run);
    Join(T1);
    for (Thread = T2; Thread <= Size; Thread++)
        Join(Thread);
    for (Thread = T1; Thread <= Size; Thread++)
    {
        CHECK(Calls[Thread] == 1);
        CHECK(Returns[Thread] == 1);
        CHECK(IsClear(Indexes[Thread]));
        Successes += (Outer[Thread] == STATUS_SUCCESS) + (Inner[Thread] == STATUS_SUCCESS);
    }
    CHECK(Successes == Size);
}

static void TestMutualFree(void)
{
    TestRing(T2, FreeOwnIndexOnly);
}

static void TestMutualFreeOfThree(void)
{
    TestRing(T3, FreeOwnIndexOnly);
}

static void TestMutualFreeInExit(void)
{
    TestRing(T2, SetOwnIndex);
}

static void TestMutualFreeOfThreeInExit(void)
{
    TestRing(T3, SetOwnIndex);
}

static void FreeFirstIndex(void)
{
    Outer[Self()] = RtlFlsFree(Indexes[T1]);
    CHECK(Read(&Returns[T1]) == 1);
}

static VOID NTAPI AwaitFreer(PVOID Data)
{
    (void)Data;
    Create(T2, FreeFirstIndex);
    CHECK(AwaitBlockedOrQueued(T2));
    CHECK(!IsClear(Indexes[T1]));
    Count(&Returns[T1]);
}

static void TestFreeWaitsForCallback(void)
{
    Allocate(T1, AwaitFreer);
    Create(T1, SetOwnIndex);
    Join(T1);
    Join(T2);
    CHECK(Outer[T2] == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
}

static void SetFirstIndex(void)
{
    CHECK(RtlFlsSetValue(Indexes[T1], &Indexes[Self()]) == STATUS_SUCCESS);
}

static VOID NTAPI FreeOwnWhileShared(PVOID Data)
{
    if (Self() == T3)
    {
        Release(T1);
        AwaitRelease(T3);
        Count(&Returns[T3]);
        return;
    }
    (void)Data;
    Create(T3, SetFirstIndex);
    AwaitRelease(T1);
    Release(T2);
    Inner[T1] = RtlFlsFree(Indexes[T1]);
    CHECK(Read(&Returns[T3]) == 1);
}

static void TestOwnFreeWaitsForOthers(void)
{
    Allocate(T1, FreeOwnWhileShared);
    Create(T1, SetOwnIndex);
    AwaitRelease(T2);
    CHECK(AwaitBlocked(T1));
    CHECK(!IsClear(Indexes[T1]));
    Release(T3);
    Join(T1);
    Join(T3);
    CHECK(Inner[T1] == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
}

static VOID NTAPI FreeSecondOrStay(PVOID Data)
{
    (void)Data;
    if (Self() == T2)
    {
        Inner[T2] = RtlFlsFree(Indexes[T2]);
        return;
    }
    Release(T1);
    AwaitRelease(T3);
    Count(&Returns[T3]);
}

static VOID NTAPI FreeFirst(PVOID Data)
{
    (void)Data;
    Create(T3, SetFirstIndex);
    AwaitRelease(T1);
    Create(T2, SetFirstIndex);
    CHECK(AwaitBlocked(T2));
    Release(T2);
    Inner[T1] = RtlFlsFree(Indexes[T1]);
    CHECK(Read(&Returns[T3]) == 1);
}

static void FreeSecondIndex(void)
{
    CHECK(RtlFlsSetValue(Indexes[T2], &Indexes[T1]) == STATUS_SUCCESS);
    Outer[T1] = RtlFlsFree(Indexes[T2]);
}

static void TestMutualFreeWaitsForOthers(void)
{
    Allocate(T1, FreeSecondOrStay);
    Allocate(T2, FreeFirst);
    Create(T1, FreeSecondIndex);
    AwaitRelease(T2);
    CHECK(AwaitBlocked(T1));
    CHECK(!IsClear(Indexes[T1]));
    Release(T3);
    Join(T1);
    Join(T2);
    Join(T3);
    CHECK(Inner[T1] == STATUS_SUCCESS);
    CHECK(Outer[T1] == STATUS_SUCCESS);
    CHECK(Inner[T2] == STATUS_INVALID_PARAMETER);
    CHECK(IsClear(Indexes[T1]));
    CHECK(IsClear(Indexes[T2]));
}

/* T2 frees the first index and will not wait for T1, but waits for T3, so T4 can wait for T2 */
static void SetSecondIndex(void)
{
    CHECK(RtlFlsSetValue(Indexes[T2], &Indexes[Self()]) == STATUS_SUCCESS);
}

static VOID NTAPI ChainFirst(PVOID Data)
{
    (void)Data;
    if (Self() == T3)
    {
        Release(T3);
        AwaitRelease(MAIN);
        Count(&Returns[T3]);
        return;
    }
    Inner[T1] = RtlFlsFree(Indexes[T2]);
}

static VOID NTAPI ChainSecond(PVOID Data)
{
    int Thread = Self();

    (void)Data;
    Release(Thread);
    AwaitRelease(Thread == T2 ? T1 : THREADS);
    Inner[Thread] = RtlFlsFree(Indexes[Thread == T2 ? T1 : T2]);
    if (Thread == T4)
        CHECK(Read(&Returns[T2]) == 1);
    Count(&Returns[Thread]);
}

static void TestChainWaitsForOthers(void)
{
    Allocate(T1, ChainFirst);
    Allocate(T2, ChainSecond);
    Create(T3, SetFirstIndex);
    AwaitRelease(T3);
    Create(T2, SetSecondIndex);
    AwaitRelease(T2);
    Create(T4, SetSecondIndex);
    AwaitRelease(T4);
    Create(T1, SetFirstIndex);
    CHECK(AwaitBlocked(T1));
    Release(T1);
    CHECK(AwaitBlocked(T2));
    Release(THREADS);
    CHECK(AwaitBlocked(T4));
    Release(MAIN);
    Join(T1);
    Join(T2);
    Join(T3);
    Join(T4);
    CHECK(Inner[T2] == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
    CHECK(IsClear(Indexes[T2]));
}

/* T2 will not wait for T3 once it looks, so T4 needs only T2 and T1 can wait for T4 */
static VOID NTAPI WaitOrStayInFirst(PVOID Data)
{
    if (Self() == T3)
    {
        Inner[T3] = RtlFlsFree(Indexes[T2]);
        return;
    }
    (void)Data;
    Release(T2);
    AwaitRelease(MAIN);
}

static VOID NTAPI FreeThirdOrFirst(PVOID Data)
{
    (void)Data;
    if (Self() == T2)
    {
        SetFirstIndex();
        Inner[T2] = RtlFlsFree(Indexes[T1]);
        return;
    }
    Release(T1);
    AwaitRelease(T4);
    Inner[T1] = RtlFlsFree(Indexes[T3]);
    CHECK(Read(&Returns[T4]) == 1);
}

static VOID NTAPI FreeFirstInThird(PVOID Data)
{
    (void)Data;
    Inner[T4] = RtlFlsFree(Indexes[T1]);
    Count(&Returns[T4]);
}

static void SetThirdIndex(void)
{
    CHECK(RtlFlsSetValue(Indexes[T3], &Indexes[Self()]) == STATUS_SUCCESS);
}

static void TestUndecidedFreeWaitsForOthers(void)
{
    Allocate(T1, WaitOrStayInFirst);
    Allocate(T2, FreeThirdOrFirst);
    Allocate(T3, FreeFirstInThird);
    Create(T1, SetSecondIndex);
    AwaitRelease(T1);
    Create(T2, SetSecondIndex);
    AwaitRelease(T2);
    Create(T3, SetFirstIndex);
    CHECK(AwaitBlocked(T3));
    Create(T4, SetThirdIndex);
    CHECK(AwaitBlocked(T4));
    Release(T4);
    CHECK(AwaitBlocked(T1));
    Release(MAIN);
    Join(T1);
    Join(T2);
    Join(T3);
    Join(T4);
    CHECK(Inner[T1] == STATUS_SUCCESS && Inner[T2] == STATUS_SUCCESS && Inner[T3] == STATUS_SUCCESS);
    CHECK(Inner[T4] == STATUS_INVALID_PARAMETER);
    CHECK(IsClear(Indexes[T1]) && IsClear(Indexes[T2]) && IsClear(Indexes[T3]));
}

static int NestedTarget;

static VOID NTAPI NestedOuter(PVOID Data)
{
    (void)Data;
    Count(&Calls[T1]);
    CHECK(RtlFlsFree(Indexes[T3]) == STATUS_SUCCESS);
}

static VOID NTAPI NestedInner(PVOID Data)
{
    (void)Data;
    Count(&Calls[T3]);
    Create(T2, FreeOwnIndex);
    AwaitRelease(T2);
    CHECK(RtlFlsFree(Indexes[T2]) == STATUS_INVALID_PARAMETER);
}

static VOID NTAPI NestedOther(PVOID Data)
{
    (void)Data;
    Count(&Calls[T2]);
    Release(T2);
    CHECK(AwaitBlocked(T1));
    CHECK(RtlFlsFree(Indexes[NestedTarget]) == STATUS_INVALID_PARAMETER);
}

static void FreeNestedIndexes(void)
{
    CHECK(RtlFlsSetValue(Indexes[T3], &Indexes[T3]) == STATUS_SUCCESS);
    FreeOwnIndex();
}

static void TestNestedMutualFree(void)
{
    for (NestedTarget = T1; NestedTarget <= T3; NestedTarget += T3 - T1)
    {
        memset(Calls, 0, sizeof(Calls));
        memset(Released, 0, sizeof(Released));
        Allocate(T1, NestedOuter);
        Allocate(T2, NestedOther);
        Allocate(T3, NestedInner);
        Create(T1, FreeNestedIndexes);
        Join(T1);
        Join(T2);
        CHECK(Outer[T1] == STATUS_SUCCESS && Outer[T2] == STATUS_SUCCESS);
        CHECK(Calls[T1] == 1 && Calls[T2] == 1 && Calls[T3] == 1);
        CHECK(IsClear(Indexes[T1]) && IsClear(Indexes[T2]) && IsClear(Indexes[T3]));
    }
}

static VOID NTAPI StayInCallback(PVOID Data)
{
    (void)Data;
    Release(T3);
    AwaitRelease(MAIN);
}

static void FreeFirstIndexOnly(void)
{
    Outer[Self()] = RtlFlsFree(Indexes[T1]);
}

static VOID NTAPI AwaitSecondFreer(PVOID Data)
{
    (void)Data;
    AwaitRelease(T4);
}

static void SetTwoIndexes(void)
{
    SetFirstIndex();
    SetSecondIndex();
}

static void FreeFirstIndexLast(void)
{
    Current->RunsAfter = T2;
    CHECK(RtlFlsSetValue(Indexes[T1], &Indexes[T1]) == STATUS_SUCCESS);
    FreeFirstIndexOnly();
    Join(T2);
    Release(T4);
}

static VOID NTAPI StartOtherCall(PVOID Data)
{
    if (Data != &Indexes[T1])
    {
        StayInCallback(Data);
        return;
    }
    Create(T3, SetTwoIndexes);
    AwaitRelease(T3);
}

static void TestSecondFreeWaitsForFirst(void)
{
    Allocate(T1, StartOtherCall);
    Allocate(T2, AwaitSecondFreer);
    CHECK(Indexes[T1] < Indexes[T2]);
    Create(T1, FreeFirstIndexLast);
    CHECK(AwaitBlocked(T1));
    Create(T2, FreeFirstIndexOnly);
    CHECK(AwaitBlocked(T2));
    Release(MAIN);
    Join(T1);
    Join(T3);
    CHECK(Outer[T1] == STATUS_SUCCESS);
    CHECK(Outer[T2] == STATUS_INVALID_PARAMETER);
    CHECK(IsClear(Indexes[T1]));
    CHECK(RtlFlsFree(Indexes[T2]) == STATUS_SUCCESS);
}

static VOID NTAPI AwaitFirstFreer(PVOID Data)
{
    (void)Data;
    Join(T1);
}

static void TestReturnWakesFree(void)
{
    Allocate(T1, StayInCallback);
    Allocate(T2, AwaitFirstFreer);
    CHECK(Indexes[T1] < Indexes[T2]);
    Create(T3, SetTwoIndexes);
    AwaitRelease(T3);
    Create(T1, FreeFirstIndexOnly);
    CHECK(AwaitBlocked(T1));
    Release(MAIN);
    Join(T3);
    CHECK(Outer[T1] == STATUS_SUCCESS);
    CHECK(RtlFlsFree(Indexes[T2]) == STATUS_SUCCESS);
}

static VOID NTAPI ReuseIndex(PVOID Data)
{
    ULONG Index;

    (void)Data;
    Count(&Returns[T1]);
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
    CHECK(RtlFlsAlloc(CountCall, &Index) == STATUS_SUCCESS);
    CHECK(Index == Indexes[T1]);
}

static void TestReuseInExit(void)
{
    Allocate(T1, ReuseIndex);
    Create(T1, SetOwnIndex);
    Join(T1);
    CHECK(Returns[T1] == 1);
    CHECK(Calls[T1] == 0);
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
    CHECK(Calls[T1] == 0);
}

static VOID NTAPI FreeFirstInCallback(PVOID Data)
{
    (void)Data;
    Inner[T3] = RtlFlsFree(Indexes[T1]);
    CHECK(Read(&Returns[T1]) == 1);
}

static VOID NTAPI WaitThenStay(PVOID Data)
{
    ULONG Index = Indexes[T2];

    (void)Data;
    CHECK(RtlFlsFree(Index) == STATUS_SUCCESS);
    Allocate(T2, FreeFirstInCallback);
    CHECK(Indexes[T2] == Index);
    Create(T3, SetSecondIndex);
    CHECK(AwaitBlocked(T3));
    Count(&Returns[T1]);
}

static VOID NTAPI StayUntilBlocked(PVOID Data)
{
    (void)Data;
    Release(T2);
    CHECK(AwaitBlocked(T1));
}

static void AwaitSecondAndSetFirst(void)
{
    AwaitRelease(T2);
    SetFirstIndex();
}

static void TestPastWaitIsForgotten(void)
{
    Allocate(T1, WaitThenStay);
    Allocate(T2, StayUntilBlocked);
    Create(T1, AwaitSecondAndSetFirst);
    Create(T2, SetSecondIndex);
    Join(T1);
    Join(T2);
    Join(T3);
    CHECK(Inner[T3] == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
    CHECK(RtlFlsFree(Indexes[T2]) == STATUS_SUCCESS);
}

static VOID NTAPI RaiseInNestedFree(PVOID Data)
{
    (void)Data;
    if (Count(&Calls[T1]) == 1)
        RtlFlsFree(Indexes[T1]);
    RtlRaiseStatus(STATUS_ACCESS_VIOLATION);
}

static void CatchInFree(void)
{
    volatile BOOLEAN Raised = FALSE;

    _SEH2_TRY
    {
        RtlFlsFree(Indexes[T1]);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Raised = TRUE;
    }
    _SEH2_END;
    CHECK(Raised);
}

static void SetThenCatch(void)
{
    SetOwnIndex();
    CatchInFree();
}

static void TestExceptionInNestedFree(void)
{
    Allocate(T1, RaiseInNestedFree);
    CHECK(RtlFlsSetValue(Indexes[T1], &Indexes[T1]) == STATUS_SUCCESS);
    Create(T1, SetThenCatch);
    Join(T1);
    CHECK(Calls[T1] == 2);
    Create(T2, FreeFirstIndexOnly);
    Join(T2);
    CHECK(Outer[T2] == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
}

/* After the exception nobody frees the first index, so T3 waits for the callback of T2 and T2 waits for T1 */
static VOID NTAPI RaiseWaitOrStay(PVOID Data)
{
    if (Self() == T1)
        RtlRaiseStatus(STATUS_ACCESS_VIOLATION);
    if (Self() == T2)
        Inner[T2] = RtlFlsFree(Indexes[T2]);
    else
        StayInCallback(Data);
}

static VOID NTAPI FreeThirdAfterException(PVOID Data)
{
    (void)Data;
    Create(T2, SetFirstIndex);
    CHECK(AwaitBlocked(T2));
    Release(T1);
    CatchInFree();
    Create(T3, SetOwnIndex);
    CHECK(AwaitBlocked(T3));
    Inner[T1] = RtlFlsFree(Indexes[T3]);
}

static VOID NTAPI FreeFirstInExit(PVOID Data)
{
    (void)Data;
    Inner[T3] = RtlFlsFree(Indexes[T1]);
}

static void TestMutualFreeAfterException(void)
{
    Allocate(T1, RaiseWaitOrStay);
    Allocate(T2, FreeThirdAfterException);
    Allocate(T3, FreeFirstInExit);
    Create(T4, SetFirstIndex);
    AwaitRelease(T3);
    Create(T1, SetSecondIndex);
    AwaitRelease(T1);
    CHECK(AwaitBlocked(T1));
    CHECK(RtlFlsSetValue(Indexes[T1], &Indexes[MAIN]) == STATUS_SUCCESS);
    Release(MAIN);
    Join(T1);
    Join(T2);
    Join(T3);
    Join(T4);
    CHECK(Inner[T1] == STATUS_SUCCESS && Inner[T2] == STATUS_SUCCESS && Inner[T3] == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]) && IsClear(Indexes[T2]) && IsClear(Indexes[T3]));
}

static void TestShutdownDoesNotWait(void)
{
    Allocate(T1, StayInCallback);
    Create(T1, SetOwnIndex);
    AwaitRelease(T3);
    ShutdownThread = Current;
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
    ShutdownThread = NULL;
    Release(MAIN);
    Join(T1);
}

static VOID NTAPI EndThread(PVOID Data)
{
    (void)Data;
    if (Count(&Calls[T1]) == 1)
    {
        Finish();
        pthread_exit(NULL);
    }
}

static void TestThreadEndsInCallback(void)
{
    Allocate(T1, EndThread);
    Create(T1, SetOwnIndex);
    Join(T1);
    CHECK(Calls[T1] == 2);
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
}

static BOOLEAN IsBeingFreed(ULONG Index)
{
    ULONG IndexInChunk, ChunkIndex = RtlpFlsChunkIndexFromIndex(Index, &IndexInChunk);
    PFLS_CALLBACK Slot;
    BOOLEAN BeingFreed;

    RtlEnterCriticalSection(&RtlpFlsLock);
    Slot = &RtlpFlsData.FlsCallbackChunks[ChunkIndex]->Callbacks[IndexInChunk];
    BeingFreed = Slot->Unknown != NULL;
    RtlLeaveCriticalSection(&RtlpFlsLock);
    return BeingFreed;
}

static void TestThreadEndsInFree(void)
{
    Allocate(T1, EndThread);
    Create(T1, FreeOwnIndex);
    Join(T1);
    CHECK(Calls[T1] == 1);
    CHECK(Outer[T1] == STATUS_NOT_SET);
    CHECK(!IsBeingFreed(Indexes[T1]));
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
}

/* The value belongs to another thread, so the one that ends has no FLS data */
static void TestThreadWithoutDataEndsInFree(void)
{
    Allocate(T1, EndThread);
    CHECK(RtlFlsSetValue(Indexes[T1], &Indexes[T1]) == STATUS_SUCCESS);
    Create(T1, FreeOwnIndexOnly);
    Join(T1);
    CHECK(Calls[T1] == 1);
    CHECK(!IsBeingFreed(Indexes[T1]));
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
}

static VOID NTAPI FreeInCallback(PVOID Data)
{
    (void)Data;
    if (Count(&Calls[T1]) == 1)
    {
        SetFirstIndex();
        RtlFlsFree(Indexes[T1]);
        return;
    }
    if (Read(&Calls[T1]) == 2)
    {
        Finish();
        pthread_exit(NULL);
    }
}

static void TestThreadEndsInNestedFree(void)
{
    Allocate(T1, FreeInCallback);
    Create(T1, FreeOwnIndex);
    Join(T1);
    CHECK(Calls[T1] == 2);
    CHECK(!IsBeingFreed(Indexes[T1]));
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
}

static VOID NTAPI EndThreadWhileAwaited(PVOID Data)
{
    Create(T2, FreeFirstIndexOnly);
    CHECK(AwaitBlockedOrQueued(T2));
    EndThread(Data);
}

static void TestThreadEndWakesFree(void)
{
    int WithData;

    for (WithData = 0; WithData < 2; WithData++)
    {
        memset(Calls, 0, sizeof(Calls));
        Allocate(T1, EndThreadWhileAwaited);
        if (!WithData)
            CHECK(RtlFlsSetValue(Indexes[T1], &Indexes[T1]) == STATUS_SUCCESS);
        Create(T1, WithData ? FreeOwnIndex : FreeOwnIndexOnly);
        Join(T1);
        Join(T2);
        CHECK(Calls[T1] == 1);
        CHECK(Outer[T2] == STATUS_SUCCESS);
        CHECK(IsClear(Indexes[T1]));
    }
}

static void FreeSecondIndexOnly(void)
{
    Outer[Self()] = RtlFlsFree(Indexes[T2]);
}

static void TestThreadEndKeepsOtherCalls(void)
{
    Allocate(T1, EndThread);
    Allocate(T2, StayInCallback);
    CHECK(RtlFlsSetValue(Indexes[T2], &Indexes[T2]) == STATUS_SUCCESS);
    Create(T2, FreeSecondIndexOnly);
    AwaitRelease(T3);
    Create(T1, FreeOwnIndex);
    Join(T1);
    CHECK(!IsBeingFreed(Indexes[T1]));
    CHECK(IsBeingFreed(Indexes[T2]));
    Release(MAIN);
    Join(T2);
    CHECK(Outer[T2] == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T2]));
    CHECK(RtlFlsFree(Indexes[T1]) == STATUS_SUCCESS);
}

static PTEB_FLS_DATA Fiber;

static VOID NTAPI DeleteFiberInFree(PVOID Data)
{
    (void)Data;
    if (Count(&Calls[T1]) != 1)
        return;
    RtlProcessFlsData(Fiber, 3);
    CHECK(IsBeingFreed(Indexes[T1]));
    Create(T2, FreeFirstIndexOnly);
    CHECK(AwaitBlocked(T2));
    Count(&Returns[T1]);
}

static void FreeWithFiber(void)
{
    if (Fiber)
    {
        CHECK(RtlFlsSetValue(Indexes[T2], &Indexes[T2]) == STATUS_SUCCESS);
        Fiber = Current->Teb.FlsData;
        Current->Teb.FlsData = NULL;
    }
    FreeOwnIndexOnly();
}

/* Without data, neither the fiber nor the thread has any */
static void TestDeleteFiberInFree(void)
{
    int WithData;

    for (WithData = 0; WithData < 2; WithData++)
    {
        memset(Calls, 0, sizeof(Calls));
        Allocate(T1, DeleteFiberInFree);
        Allocate(T2, CountCall);
        CHECK(RtlFlsSetValue(Indexes[T1], &Indexes[T1]) == STATUS_SUCCESS);
        Fiber = WithData ? Current->Teb.FlsData : NULL;
        Create(T1, FreeWithFiber);
        Join(T1);
        Join(T2);
        CHECK(Calls[T1] == 1);
        CHECK(Calls[T2] == WithData);
        CHECK(Outer[T1] == STATUS_SUCCESS);
        CHECK(Outer[T2] == STATUS_INVALID_PARAMETER);
        CHECK(IsClear(Indexes[T1]));
        CHECK(RtlFlsFree(Indexes[T2]) == STATUS_SUCCESS);
    }
}

static VOID NTAPI DeleteFiberWhileFreeing(PVOID Data)
{
    (void)Data;
    if (Count(&Calls[T1]) != 1)
        return;
    Create(T2, FreeFirstIndexOnly);
    CHECK(AwaitBlockedOrQueued(T2));
    RtlProcessFlsData(Fiber, 3);
    CHECK(Read(&Calls[T1]) == 2);
}

static void ExitWithFiber(void)
{
    SetOwnIndex();
    Fiber = Current->Teb.FlsData;
    Current->Teb.FlsData = NULL;
    SetOwnIndex();
}

static void TestDeleteFiberWhileFreeing(void)
{
    Allocate(T1, DeleteFiberWhileFreeing);
    Create(T1, ExitWithFiber);
    Join(T1);
    Join(T2);
    CHECK(Calls[T1] == 2);
    CHECK(Outer[T2] == STATUS_SUCCESS);
    CHECK(IsClear(Indexes[T1]));
}

int main(int argc, char **argv)
{
    static const struct
    {
        const char *Name;
        void (*Test)(void);
    } Cases[] =
    {
        { "join-in-free", TestJoinInFree },
        { "join-in-exit", TestJoinInExit },
        { "mutual-free", TestMutualFree },
        { "mutual-free-of-three", TestMutualFreeOfThree },
        { "mutual-free-in-exit", TestMutualFreeInExit },
        { "mutual-free-of-three-in-exit", TestMutualFreeOfThreeInExit },
        { "free-waits-for-callback", TestFreeWaitsForCallback },
        { "own-free-waits-for-others", TestOwnFreeWaitsForOthers },
        { "mutual-free-waits-for-others", TestMutualFreeWaitsForOthers },
        { "chain-waits-for-others", TestChainWaitsForOthers },
        { "undecided-free-waits-for-others", TestUndecidedFreeWaitsForOthers },
        { "nested-mutual-free", TestNestedMutualFree },
        { "second-free-waits-for-first", TestSecondFreeWaitsForFirst },
        { "return-wakes-free", TestReturnWakesFree },
        { "reuse-in-exit", TestReuseInExit },
        { "past-wait-is-forgotten", TestPastWaitIsForgotten },
        { "exception-in-nested-free", TestExceptionInNestedFree },
        { "mutual-free-after-exception", TestMutualFreeAfterException },
        { "shutdown-does-not-wait", TestShutdownDoesNotWait },
        { "thread-ends-in-callback", TestThreadEndsInCallback },
        { "thread-ends-in-free", TestThreadEndsInFree },
        { "thread-without-data-ends-in-free", TestThreadWithoutDataEndsInFree },
        { "thread-ends-in-nested-free", TestThreadEndsInNestedFree },
        { "thread-end-wakes-free", TestThreadEndWakesFree },
        { "thread-end-keeps-other-calls", TestThreadEndKeepsOtherCalls },
        { "delete-fiber-in-free", TestDeleteFiberInFree },
        { "delete-fiber-while-freeing", TestDeleteFiberWhileFreeing },
    };
    unsigned int i, Thread;

    Current = &Threads[MAIN];
    Current->Teb.ClientId.UniqueThread = Current;
    Current->Teb.ProcessEnvironmentBlock = &Current->Peb;
    for (i = 0; i < RTL_NUMBER_OF(Cases); i++)
    {
        if (argc > 1 && strcmp(argv[1], Cases[i].Name))
            continue;
        Case = Cases[i].Name;
        memset(Calls, 0, sizeof(Calls));
        memset(Returns, 0, sizeof(Returns));
        memset(Released, 0, sizeof(Released));
        for (Thread = 0; Thread < THREADS; Thread++)
            Outer[Thread] = Inner[Thread] = STATUS_NOT_SET;
        Cases[i].Test();
    }
    RtlProcessFlsData(Current->Teb.FlsData, 3);
    for (i = 0; i < RTL_NUMBER_OF(RtlpFlsData.FlsCallbackChunks); i++)
        free(RtlpFlsData.FlsCallbackChunks[i]);
    return HOST_CHECK_DONE();
}
