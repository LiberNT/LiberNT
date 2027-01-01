/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The table that finds the context of a socket: its results, its behaviour without memory and its use from many threads
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "dll/win32/ws2help/precomp.h"
#include <hostatomic.h>
#include "dll/win32/ws2help/context.c"
#include <pseh/pseh2.h>
#include <hostcheck.h>

#define NO_LIMIT    (-1)
#define CRASHED     0xDEADu
#define FAILED_INIT 0x1234u
#define UNTOUCHED   ((PWAH_HANDLE_TABLE)(ULONG_PTR)0x5A5A)
#define ALIVE       0x600DF00D
#define MAX_LOCKS   512
#define MAX_SEEN    32

#define TABLES      24
#define FIXED       8
#define MOVING      48
#define ROUNDS      12
#define LOOKUPS     6000
#define CHANGERS    2
#define READERS     2

typedef struct
{
    WSH_HANDLE Header;
    LONG Alive;
} CONTEXT_OBJECT, *PCONTEXT_OBJECT;

HANDLE GlobalHeap = (HANDLE)(ULONG_PTR)0x4EA9;
BOOL Ws2helpInitialized;
static DWORD InitializeResult;

static pthread_rwlock_t LookupLocks[MAX_LOCKS];
static pthread_mutex_t ChangeLocks[MAX_LOCKS];
static LONG LookupLockCount, ChangeLockCount, LiveChangeLocks, LocksLeft = NO_LIMIT;
static LONG AllocationsLeft = NO_LIMIT, LiveAllocations, AllocatedWhileLocked, Requests;
static SIZE_T LastRequest;
static __thread LONG LookupsHeld;
/* A context whose references are looked at when a lookup lets the table go */
static PWAH_HANDLE Watched;
static LONG WatchedReferences;

DWORD WINAPI Ws2helpInitialize(VOID)
{
    if (InitializeResult == ERROR_SUCCESS)
        Ws2helpInitialized = TRUE;

    return InitializeResult;
}

LPVOID WINAPI HeapAlloc(HANDLE Heap, DWORD Flags, SIZE_T Size)
{
    PVOID Memory;

    if (LookupsHeld)
        __atomic_add_fetch(&AllocatedWhileLocked, 1, __ATOMIC_SEQ_CST);

    __atomic_add_fetch(&Requests, 1, __ATOMIC_SEQ_CST);
    __atomic_store_n(&LastRequest, Size, __ATOMIC_SEQ_CST);
    if (Heap != GlobalHeap || AllocationsLeft == 0)
        return NULL;

    if (AllocationsLeft > 0)
        AllocationsLeft--;

    Memory = malloc(Size);
    if (Memory)
    {
        memset(Memory, (Flags & HEAP_ZERO_MEMORY) ? 0 : 0xCC, Size);
        __atomic_add_fetch(&LiveAllocations, 1, __ATOMIC_SEQ_CST);
    }

    return Memory;
}

BOOL WINAPI HeapFree(HANDLE Heap, DWORD Flags, LPVOID Memory)
{
    __atomic_sub_fetch(&LiveAllocations, 1, __ATOMIC_SEQ_CST);
    free(Memory);
    return TRUE;
}

VOID WINAPI InitializeSRWLock(PSRWLOCK Lock)
{
    pthread_rwlockattr_t Attributes;
    LONG Index = __atomic_fetch_add(&LookupLockCount, 1, __ATOMIC_SEQ_CST) % MAX_LOCKS;

    pthread_rwlockattr_init(&Attributes);
    pthread_rwlockattr_setkind_np(&Attributes, PTHREAD_RWLOCK_PREFER_WRITER_NONRECURSIVE_NP);
    pthread_rwlock_init(&LookupLocks[Index], &Attributes);
    Lock->Ptr = &LookupLocks[Index];
}

VOID WINAPI AcquireSRWLockShared(PSRWLOCK Lock)
{
    pthread_rwlock_rdlock(Lock->Ptr);
    LookupsHeld++;
}

VOID WINAPI ReleaseSRWLockShared(PSRWLOCK Lock)
{
    if (Watched)
        WatchedReferences = Watched->RefCount;

    LookupsHeld--;
    pthread_rwlock_unlock(Lock->Ptr);
}

VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock)
{
    pthread_rwlock_wrlock(Lock->Ptr);
    LookupsHeld++;
}

VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock)
{
    LookupsHeld--;
    pthread_rwlock_unlock(Lock->Ptr);
}

BOOL WINAPI InitializeCriticalSectionAndSpinCount(LPCRITICAL_SECTION Section, DWORD SpinCount)
{
    pthread_mutexattr_t Attributes;
    LONG Index;

    if (LocksLeft == 0)
        return FALSE;

    if (LocksLeft > 0)
        LocksLeft--;

    Index = ChangeLockCount++ % MAX_LOCKS;
    pthread_mutexattr_init(&Attributes);
    pthread_mutexattr_settype(&Attributes, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&ChangeLocks[Index], &Attributes);
    Section->DebugInfo = (PVOID)&ChangeLocks[Index];
    Section->SpinCount = SpinCount;
    LiveChangeLocks++;
    return TRUE;
}

VOID WINAPI DeleteCriticalSection(LPCRITICAL_SECTION Section)
{
    pthread_mutex_destroy((PVOID)Section->DebugInfo);
    LiveChangeLocks--;
}

VOID WINAPI EnterCriticalSection(LPCRITICAL_SECTION Section)
{
    pthread_mutex_lock((PVOID)Section->DebugInfo);
}

VOID WINAPI LeaveCriticalSection(LPCRITICAL_SECTION Section)
{
    pthread_mutex_unlock((PVOID)Section->DebugInfo);
}

static HANDLE
At(ULONG_PTR Value)
{
    return (HANDLE)Value;
}

static PWAH_HANDLE_TABLE
NewTable(DWORD Mask)
{
    PWAH_HANDLE_TABLE Table = NULL;

    gHandleToIndexMask = Mask;
    HOST_CHECK(WahCreateHandleContextTable(&Table) == ERROR_SUCCESS);
    if (!Table)
        exit(1);

    return Table;
}

static DWORD
Remove(PWAH_HANDLE_TABLE Table, PWAH_HANDLE Context)
{
    volatile DWORD Result = CRASHED;

    _SEH2_TRY
    {
        Result = WahRemoveHandleContext(Table, Context);
    }
    _SEH2_EXCEPT(EXCEPTION_EXECUTE_HANDLER)
    {
        Result = CRASHED;
    }
    _SEH2_END;

    return Result;
}

/* A lookup that leaves no reference behind */
static BOOL
Finds(PWAH_HANDLE_TABLE Table, PWAH_HANDLE Context)
{
    PWAH_HANDLE Found = WahReferenceContextByHandle(Table, Context->Handle);

    if (Found)
        InterlockedDecrement(&Found->RefCount);

    return Found == Context;
}

static SIZE_T
BytesOf(DWORD Size)
{
    return FIELD_OFFSET(WSH_HASH_TABLE, Handles) + Size * sizeof(PWAH_HANDLE);
}

static void
TestCreate(void)
{
    PWAH_HANDLE_TABLE Table = UNTOUCHED;

    gHandleToIndexMask = 7;
    InitializeResult = FAILED_INIT;
    HOST_CHECK(WahCreateHandleContextTable(&Table) == FAILED_INIT);
    HOST_CHECK(Table == UNTOUCHED);

    InitializeResult = ERROR_SUCCESS;
    AllocationsLeft = 0;
    HOST_CHECK(WahCreateHandleContextTable(&Table) == WSA_NOT_ENOUGH_MEMORY);
    HOST_CHECK(Table == UNTOUCHED);
    AllocationsLeft = NO_LIMIT;
    HOST_CHECK(Ws2helpInitialized);

    LocksLeft = 3;
    HOST_CHECK(WahCreateHandleContextTable(&Table) == WSA_NOT_ENOUGH_MEMORY);
    LocksLeft = NO_LIMIT;
    HOST_CHECK(Table == UNTOUCHED);
    HOST_CHECK(LiveChangeLocks == 0);
    HOST_CHECK(LiveAllocations == 0);

    LiveChangeLocks = LiveAllocations = 0;
    Table = NewTable(7);
    HOST_CHECK(LiveChangeLocks == 8);
    HOST_CHECK(LiveAllocations == 1);
    HOST_CHECK(WahDestroyHandleContextTable(Table) == ERROR_SUCCESS);
    HOST_CHECK(LiveChangeLocks == 0);
    HOST_CHECK(LiveAllocations == 0);
    HOST_CHECK(WahDestroyHandleContextTable(NULL) == ERROR_INVALID_PARAMETER);
}

static void
TestInsertAndRemove(void)
{
    PWAH_HANDLE_TABLE Table = NewTable(7);
    WSH_HANDLE First = { 1, At(0x100) }, Same = { 1, At(0x100) }, Never = { 1, At(0x104) }, Beside = { 1, At(0x120) };

    HOST_CHECK_MSG(Remove(Table, &First) == ERROR_INVALID_PARAMETER, "nothing was ever inserted");
    HOST_CHECK(WahReferenceContextByHandle(Table, First.Handle) == NULL);
    HOST_CHECK(WahReferenceContextByHandle(Table, NULL) == NULL);
    HOST_CHECK(WahReferenceContextByHandle(Table, INVALID_HANDLE_VALUE) == NULL);

    HOST_CHECK(WahInsertHandleContext(Table, &First) == &First);
    HOST_CHECK(First.RefCount == 1);
    Watched = &First;
    WatchedReferences = 2;
    HOST_CHECK(WahReferenceContextByHandle(Table, First.Handle) == &First);
    HOST_CHECK(First.RefCount == 2);
    HOST_CHECK_MSG(WatchedReferences == 2, "the reference is taken while the table is held");
    Watched = NULL;
    HOST_CHECK(WahReferenceContextByHandle(Table, First.Handle) == &First);
    HOST_CHECK(First.RefCount == 3);

    /* 0x100 + 31 * 32 is in the bucket and in the slot of 0x100 */
    HOST_CHECK(WahReferenceContextByHandle(Table, At(0x100 + 31 * 32)) == NULL);
    HOST_CHECK(First.RefCount == 3);

    HOST_CHECK_MSG(Remove(Table, &Never) == ERROR_INVALID_PARAMETER, "nothing in its bucket");
    HOST_CHECK_MSG(Remove(Table, &Beside) == ERROR_INVALID_PARAMETER, "another one in its bucket");
    HOST_CHECK_MSG(Remove(Table, &Same) == ERROR_INVALID_PARAMETER, "another context with this handle");
    HOST_CHECK(Finds(Table, &First));

    HOST_CHECK(WahInsertHandleContext(Table, &Same) == &First);
    HOST_CHECK(Finds(Table, &Same));
    HOST_CHECK(WahInsertHandleContext(Table, &Same) == &Same);
    HOST_CHECK(First.RefCount == 3 && Same.RefCount == 1);
    HOST_CHECK(Remove(Table, &First) == ERROR_INVALID_PARAMETER);
    HOST_CHECK(Remove(Table, &Same) == ERROR_SUCCESS);
    HOST_CHECK(Same.RefCount == 1);
    HOST_CHECK(WahReferenceContextByHandle(Table, First.Handle) == NULL);
    HOST_CHECK(Remove(Table, &Same) == ERROR_INVALID_PARAMETER);
    HOST_CHECK(WahInsertHandleContext(Table, &First) == &First);
    HOST_CHECK(Finds(Table, &First));

    HOST_CHECK(WahDestroyHandleContextTable(Table) == ERROR_SUCCESS);
    HOST_CHECK(LiveAllocations == 0 && LiveChangeLocks == 0);
}

static void
TestNoMemory(void)
{
    PWAH_HANDLE_TABLE Table = NewTable(7);
    WSH_HANDLE First = { 1, At(0x100) }, Second = { 1, At(0x100 + 31 * 32) }, Third = { 1, At(0x120) }, Again = { 1, At(0x100) };

    AllocationsLeft = 0;
    HOST_CHECK_MSG(WahInsertHandleContext(Table, &First) == NULL, "no memory for the first context");
    HOST_CHECK(WahReferenceContextByHandle(Table, First.Handle) == NULL);
    HOST_CHECK(Remove(Table, &First) == ERROR_INVALID_PARAMETER);

    AllocationsLeft = NO_LIMIT;
    HOST_CHECK(WahInsertHandleContext(Table, &First) == &First);

    AllocationsLeft = 0;
    HOST_CHECK_MSG(WahInsertHandleContext(Table, &Second) == NULL, "no memory for a larger bucket");
    HOST_CHECK(WahReferenceContextByHandle(Table, Second.Handle) == NULL);
    HOST_CHECK(Remove(Table, &Second) == ERROR_INVALID_PARAMETER);
    HOST_CHECK(Finds(Table, &First));
    HOST_CHECK_MSG(WahInsertHandleContext(Table, &Third) == &Third, "a free slot needs no memory");
    HOST_CHECK_MSG(WahInsertHandleContext(Table, &Again) == &First, "nor does a handle that is there");
    HOST_CHECK(Finds(Table, &Again) && Finds(Table, &Third));

    AllocationsLeft = NO_LIMIT;
    HOST_CHECK(WahInsertHandleContext(Table, &Second) == &Second);
    HOST_CHECK(Finds(Table, &Again) && Finds(Table, &Second) && Finds(Table, &Third));

    HOST_CHECK(WahDestroyHandleContextTable(Table) == ERROR_SUCCESS);
    HOST_CHECK(LiveAllocations == 0 && LiveChangeLocks == 0);
}

/* The distance of a pair is a multiple of the sizes at which the two collide */
static void
TestGrowth(void)
{
    static const ULONG_PTR Distances[] =
    {
        261983,
        (ULONG_PTR)32749 * 65537 * 131071,
        (ULONG_PTR)2053 * 4099 * 8191 * 16381,
        (ULONG_PTR)31 * 61 * 127 * 257 * 521 * 1031
    };
    PWAH_HANDLE_TABLE Table = NewTable(0);
    WSH_HANDLE Pairs[ARRAYSIZE(Distances)][2];
    LONG Before;
    int Pair, Other;

    for (Pair = 0; Pair < ARRAYSIZE(Distances); Pair++)
    {
        Pairs[Pair][0] = (WSH_HANDLE){ 1, At(4 + 4 * Pair) };
        Pairs[Pair][1] = (WSH_HANDLE){ 1, At(4 + 4 * Pair + Distances[Pair]) };

        Before = Requests;
        HOST_CHECK(WahInsertHandleContext(Table, &Pairs[Pair][0]) == &Pairs[Pair][0]);
        HOST_CHECK_MSG(Requests - Before == (Pair == 0), "pair %d: %d", Pair, (int)(Requests - Before));
        if (Pair == 0)
            HOST_CHECK(LastRequest == BytesOf(31));

        Before = Requests;
        HOST_CHECK(WahInsertHandleContext(Table, &Pairs[Pair][1]) == &Pairs[Pair][1]);
        if (Pair == ARRAYSIZE(Distances) - 1)
        {
            HOST_CHECK_MSG(Requests - Before == 14, "%d", (int)(Requests - Before));
            HOST_CHECK_MSG(LastRequest == BytesOf(2 * 261983), "%zu", (size_t)LastRequest);
        }
        else
        {
            HOST_CHECK_MSG(Requests == Before, "pair %d: %d", Pair, (int)(Requests - Before));
        }

        for (Other = 0; Other <= Pair; Other++)
            HOST_CHECK_MSG(Finds(Table, &Pairs[Other][0]) && Finds(Table, &Pairs[Other][1]), "%d after %d", Other, Pair);
    }

    HOST_CHECK(LiveAllocations == 2);
    HOST_CHECK(WahDestroyHandleContextTable(Table) == ERROR_SUCCESS);
    HOST_CHECK(LiveAllocations == 0 && LiveChangeLocks == 0);
    HOST_CHECK(AllocatedWhileLocked == 0);
}

static struct
{
    PWAH_HANDLE_TABLE Table;
    PWAH_HANDLE Seen[MAX_SEEN], Added;
    int Count, StopAfter, Removed;
    BOOL Remove;
} Walk;

static BOOL WINAPI
Visit(PVOID Context, PWAH_HANDLE Found)
{
    HOST_CHECK(Context == &Walk);
    HOST_CHECK(LookupsHeld == 0);

    if (Walk.Count < MAX_SEEN)
        Walk.Seen[Walk.Count] = Found;
    Walk.Count++;

    HOST_CHECK(Finds(Walk.Table, Found));
    if (Walk.Remove && Remove(Walk.Table, Found) == ERROR_SUCCESS)
        Walk.Removed++;

    if (Walk.Added)
    {
        HOST_CHECK(WahInsertHandleContext(Walk.Table, Walk.Added) == Walk.Added);
        Walk.Added = NULL;
    }

    return Walk.Count == Walk.StopAfter ? FALSE : 2;
}

static BOOL
Enumerate(PWAH_HANDLE_TABLE Table, int StopAfter, BOOL RemoveThem, PWAH_HANDLE Added)
{
    memset(&Walk, 0, sizeof(Walk));
    Walk.Table = Table;
    Walk.StopAfter = StopAfter;
    Walk.Remove = RemoveThem;
    Walk.Added = Added;
    return WahEnumerateHandleContexts(Table, Visit, &Walk);
}

static void
TestEnumerate(void)
{
    PWAH_HANDLE_TABLE Table = NewTable(7);
    /* In the order of their buckets, then of their slots */
    WSH_HANDLE Contexts[] =
    {
        { 1, At(0x1F * 0x20) }, { 1, At(0x100) }, { 1, At(0x104) }, { 1, At(0x11C) }
    };
    WSH_HANDLE Collides = { 1, At(0x100 + 31 * 32) };
    int Index;

    HOST_CHECK(Enumerate(Table, 0, FALSE, NULL) == TRUE);
    HOST_CHECK(Walk.Count == 0);

    for (Index = ARRAYSIZE(Contexts) - 1; Index >= 0; Index--)
        HOST_CHECK(WahInsertHandleContext(Table, &Contexts[Index]) == &Contexts[Index]);

    HOST_CHECK(Enumerate(Table, 0, FALSE, NULL) == 2);
    HOST_CHECK(Walk.Count == ARRAYSIZE(Contexts));
    for (Index = 0; Index < ARRAYSIZE(Contexts); Index++)
        HOST_CHECK_MSG(Walk.Seen[Index] == &Contexts[Index], "%d", Index);

    HOST_CHECK(Enumerate(Table, 1, FALSE, NULL) == FALSE);
    HOST_CHECK(Walk.Count == 1);
    HOST_CHECK(Enumerate(Table, 3, FALSE, NULL) == FALSE);
    HOST_CHECK(Walk.Count == 3);
    HOST_CHECK_MSG(Finds(Table, &Contexts[0]) && Finds(Table, &Contexts[3]), "usable after a stopped enumeration");

    HOST_CHECK(Enumerate(Table, 0, FALSE, &Collides) == 2);
    HOST_CHECK(Walk.Count >= ARRAYSIZE(Contexts));
    HOST_CHECK(Finds(Table, &Collides) && Finds(Table, &Contexts[0]) && Finds(Table, &Contexts[1]));

    HOST_CHECK(Enumerate(Table, 0, TRUE, NULL) == 2);
    HOST_CHECK(Walk.Count == ARRAYSIZE(Contexts) + 1 && Walk.Removed == Walk.Count);
    HOST_CHECK(Enumerate(Table, 0, FALSE, NULL) == TRUE);
    HOST_CHECK(Walk.Count == 0);

    for (Index = 0; Index < ARRAYSIZE(Contexts); Index++)
        HOST_CHECK(Contexts[Index].RefCount == 1);

    HOST_CHECK(WahDestroyHandleContextTable(Table) == ERROR_SUCCESS);
    HOST_CHECK(LiveAllocations == 0 && LiveChangeLocks == 0);
}

static struct
{
    PWAH_HANDLE_TABLE Table;
    PCONTEXT_OBJECT Fixed[FIXED];
    pthread_barrier_t Start;
    LONG Missed, Wrong, Refused, NotRemoved, Miscounted, Found;
} Shared;

static void
Note(LONG *Counter)
{
    __atomic_add_fetch(Counter, 1, __ATOMIC_SEQ_CST);
}

/* They all collide at 31 and at 61 */
static HANDLE
MovingHandle(int Changer, int Index)
{
    return At((ULONG_PTR)4 * 31 * 61 * (1 + Changer * MOVING + Index));
}

static PCONTEXT_OBJECT
NewObject(HANDLE Handle)
{
    PCONTEXT_OBJECT Object = malloc(sizeof(*Object));

    if (!Object)
        exit(1);

    *Object = (CONTEXT_OBJECT){ { 1, Handle }, ALIVE };
    return Object;
}

static void
Release(PCONTEXT_OBJECT Object)
{
    if (InterlockedDecrement(&Object->Header.RefCount) == 0)
    {
        Object->Alive = 0;
        free(Object);
    }
}

static BOOL
LookUp(HANDLE Handle)
{
    PCONTEXT_OBJECT Object = (PCONTEXT_OBJECT)WahReferenceContextByHandle(Shared.Table, Handle);

    if (!Object)
        return FALSE;

    if (Object->Alive != ALIVE || Object->Header.Handle != Handle)
        Note(&Shared.Wrong);

    Release(Object);
    return TRUE;
}

static void *
Reader(void *Argument)
{
    unsigned int Seed = 1 + (unsigned int)(ULONG_PTR)Argument;
    int Index;

    pthread_barrier_wait(&Shared.Start);
    for (Index = 0; Index < LOOKUPS; Index++)
    {
        Seed = Seed * 1103515245 + 12345;
        if (!LookUp(Shared.Fixed[(Seed >> 16) % FIXED]->Header.Handle))
            Note(&Shared.Missed);

        if (LookUp(MovingHandle((Seed >> 8) % CHANGERS, (Seed >> 16) % MOVING)))
            Note(&Shared.Found);
    }

    return NULL;
}

static void *
Changer(void *Argument)
{
    int Number = (int)(ULONG_PTR)Argument, Round, Index;
    PCONTEXT_OBJECT Mine[MOVING], Replaced;

    pthread_barrier_wait(&Shared.Start);
    for (Round = 0; Round < ROUNDS; Round++)
    {
        for (Index = 0; Index < MOVING; Index++)
        {
            Mine[Index] = NewObject(MovingHandle(Number, Index));
            if (WahInsertHandleContext(Shared.Table, &Mine[Index]->Header) != &Mine[Index]->Header)
                Note(&Shared.Refused);

            if (!LookUp(Mine[Index]->Header.Handle))
                Note(&Shared.Missed);
        }

        for (Index = 0; Index < MOVING; Index += 5)
        {
            Replaced = Mine[Index];
            Mine[Index] = NewObject(Replaced->Header.Handle);
            if (WahInsertHandleContext(Shared.Table, &Mine[Index]->Header) != &Replaced->Header)
                Note(&Shared.Refused);
            Release(Replaced);
        }

        for (Index = 0; Index < MOVING; Index++)
        {
            if (WahRemoveHandleContext(Shared.Table, &Mine[Index]->Header) != ERROR_SUCCESS)
                Note(&Shared.NotRemoved);
            if (LookUp(MovingHandle(Number, Index)))
                Note(&Shared.NotRemoved);
            Release(Mine[Index]);
        }
    }

    return NULL;
}

static BOOL WINAPI
CountFixed(PVOID Context, PWAH_HANDLE Found)
{
    PCONTEXT_OBJECT Object = (PCONTEXT_OBJECT)Found;
    int Index;

    if (Object->Alive != ALIVE)
        Note(&Shared.Wrong);

    for (Index = 0; Index < FIXED; Index++)
        *(int *)Context += Object == Shared.Fixed[Index];

    return TRUE;
}

static void
TestThreads(void)
{
    pthread_t Threads[CHANGERS + READERS];
    int Table, Index, Round, Count;

    for (Table = 0; Table < TABLES; Table++)
    {
        Shared.Table = NewTable(1);
        for (Index = 0; Index < FIXED; Index++)
        {
            Shared.Fixed[Index] = NewObject(At(0x100 + 4 * Index));
            WahInsertHandleContext(Shared.Table, &Shared.Fixed[Index]->Header);
        }

        pthread_barrier_init(&Shared.Start, NULL, CHANGERS + READERS + 1);
        for (Index = 0; Index < CHANGERS + READERS; Index++)
            pthread_create(&Threads[Index], NULL, Index < CHANGERS ? Changer : Reader, (void *)(ULONG_PTR)Index);

        pthread_barrier_wait(&Shared.Start);
        for (Round = 0; Round < ROUNDS; Round++)
        {
            Count = 0;
            WahEnumerateHandleContexts(Shared.Table, CountFixed, &Count);
            if (Count != FIXED)
                Note(&Shared.Miscounted);
        }

        for (Index = 0; Index < CHANGERS + READERS; Index++)
            pthread_join(Threads[Index], NULL);

        pthread_barrier_destroy(&Shared.Start);
        for (Index = 0; Index < FIXED; Index++)
        {
            HOST_CHECK(Remove(Shared.Table, &Shared.Fixed[Index]->Header) == ERROR_SUCCESS);
            HOST_CHECK(Shared.Fixed[Index]->Header.RefCount == 1);
            Release(Shared.Fixed[Index]);
        }

        HOST_CHECK(WahDestroyHandleContextTable(Shared.Table) == ERROR_SUCCESS);
    }

    HOST_CHECK_MSG(Shared.Found, "no lookup met a context that comes and goes");
    HOST_CHECK_MSG(!Shared.Missed, "%d contexts not found", (int)Shared.Missed);
    HOST_CHECK_MSG(!Shared.Wrong, "%d wrong or freed contexts", (int)Shared.Wrong);
    HOST_CHECK_MSG(!Shared.Refused, "%d wrong results of an insert", (int)Shared.Refused);
    HOST_CHECK_MSG(!Shared.NotRemoved, "%d contexts still there", (int)Shared.NotRemoved);
    HOST_CHECK_MSG(!Shared.Miscounted, "%d wrong enumerations", (int)Shared.Miscounted);
    HOST_CHECK(LiveAllocations == 0 && LiveChangeLocks == 0);
    HOST_CHECK(AllocatedWhileLocked == 0);
}

int
main(void)
{
    TestCreate();
    TestInsertAndRemove();
    TestNoMemory();
    TestGrowth();
    TestEnumerate();
    TestThreads();
    return HOST_CHECK_DONE();
}
