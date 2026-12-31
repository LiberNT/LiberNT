/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The SMB engine keeps its threads for the next requests and never makes a request wait for another
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */
#include "base/services/smbc/workers.c"
#include <hostcheck.h>

#define CHECK HOST_CHECK
#define MAX_THREADS 64
#define THREAD ((HANDLE)(ULONG_PTR)0x100)

static struct { LPTHREAD_START_ROUTINE Start; PVOID Context; } Created[MAX_THREADS];
static int Threads, Started, Alive, Locked, Waits, Wakes, Ran, FailCreate, Sequence[256];
static SMBC_WORK_ITEM Items[256];
static VOID (*OnWait)(VOID);
static BOOL WaitResult;

VOID SmbcWorkerEnter(VOID) { Alive++; }
VOID SmbcWorkerLeave(VOID) { Alive--; CHECK(Alive >= 0); CHECK(!Locked); }
VOID WINAPI AcquireSRWLockExclusive(PSRWLOCK Lock) { UNREFERENCED_PARAMETER(Lock); CHECK(!Locked); Locked = 1; }
VOID WINAPI ReleaseSRWLockExclusive(PSRWLOCK Lock) { UNREFERENCED_PARAMETER(Lock); CHECK(Locked); Locked = 0; }
VOID WINAPI WakeConditionVariable(PCONDITION_VARIABLE Variable) { UNREFERENCED_PARAMETER(Variable); Wakes++; }
VOID WINAPI WakeAllConditionVariable(PCONDITION_VARIABLE Variable) { UNREFERENCED_PARAMETER(Variable); Wakes++; }
BOOL WINAPI CloseHandle(HANDLE Handle) { CHECK(Handle == THREAD); return TRUE; }

HANDLE WINAPI CreateThread(LPSECURITY_ATTRIBUTES Security, SIZE_T Stack, LPTHREAD_START_ROUTINE Start, PVOID Context,
                           DWORD Flags, PDWORD Id)
{
    UNREFERENCED_PARAMETER(Security);
    UNREFERENCED_PARAMETER(Stack);
    UNREFERENCED_PARAMETER(Flags);
    UNREFERENCED_PARAMETER(Id);
    CHECK(!Locked);
    if (FailCreate || Threads == MAX_THREADS)
        return NULL;
    Created[Threads].Start = Start;
    Created[Threads++].Context = Context;
    return THREAD;
}

/* another thread runs while this one waits: what OnWait does is what it does */
BOOL WINAPI SleepConditionVariableSRW(PCONDITION_VARIABLE Variable, PSRWLOCK Lock, DWORD Ms, ULONG Flags)
{
    BOOL Result = WaitResult;

    UNREFERENCED_PARAMETER(Variable);
    UNREFERENCED_PARAMETER(Lock);
    CHECK(Locked);
    CHECK(Ms == SMBC_WORKERS_IDLE_MS);
    CHECK(Flags == 0);
    Waits++;
    Locked = 0;
    if (OnWait != NULL)
        OnWait();
    else
        Result = FALSE;
    CHECK(!Locked);
    Locked = 1;
    return Result;
}

static VOID Record(PSMBC_WORK_ITEM Item)
{
    CHECK(!Locked);
    Sequence[Ran++] = (int)(Item - Items);
}

static BOOL Submit(int Index)
{
    Items[Index].Routine = Record;
    return SmbcWorkersRun(&Items[Index]);
}

static VOID StartNext(VOID)
{
    int Thread = Started++;

    Created[Thread].Start(Created[Thread].Context);
}

static VOID StartAll(VOID)
{
    while (Started < Threads)
        StartNext();
}

static VOID Reset(VOID)
{
    CHECK(Started == Threads);
    CHECK(Alive == 0);
    Threads = Started = Ran = Waits = Wakes = 0;
    OnWait = NULL;
    WaitResult = TRUE;
}

static int Next, Last;
static VOID SubmitNext(VOID)
{
    if (Next < Last)
        CHECK(Submit(Next++));
    else
        OnWait = NULL, WaitResult = FALSE;
}

static VOID TestReuse(VOID)
{
    int i;

    Next = 1;
    Last = 100;
    OnWait = SubmitNext;
    CHECK(Submit(0));
    StartAll();
    CHECK(Ran == 100);
    for (i = 0; i < 100; i++)
        CHECK(Sequence[i] == i);
    CHECK(Threads == 1);
    Reset();
}

/* a request that takes forever, as a watch on a folder does, holds up no other */
static VOID Busy(PSMBC_WORK_ITEM Item)
{
    UNREFERENCED_PARAMETER(Item);
    CHECK(Submit(1));
    CHECK(Submit(2));
    CHECK(Threads == 3);
    StartNext();
    StartNext();
    CHECK(Ran == 2);
}

static VOID TestBusy(VOID)
{
    Items[0].Routine = Busy;
    CHECK(SmbcWorkersRun(&Items[0]));
    StartNext();
    CHECK(Ran == 2);
    Reset();
}

/* two requests while one thread is idle: it takes one, the other gets a thread of its own */
static VOID SubmitTwo(VOID)
{
    OnWait = NULL;
    CHECK(Submit(1));
    CHECK(Threads == 1);
    CHECK(Submit(2));
    CHECK(Threads == 2);
}

static VOID TestTwoForOne(VOID)
{
    OnWait = SubmitTwo;
    CHECK(Submit(0));
    StartAll();
    CHECK(Ran == 3);
    CHECK(Threads == 2);
    Reset();
}

/* the request came in the moment the wait ran out */
static VOID SubmitLate(VOID)
{
    OnWait = NULL;
    CHECK(Submit(1));
}

static VOID TestLate(VOID)
{
    OnWait = SubmitLate;
    WaitResult = FALSE;
    CHECK(Submit(0));
    StartAll();
    CHECK(Ran == 2);
    CHECK(Threads == 1);
    Reset();
    CHECK(Submit(2));
    CHECK(Threads == 1);
    StartAll();
    CHECK(Ran == 1);
    Reset();
}

static VOID Wake(VOID)
{
    if (Waits > 3)
        OnWait = SubmitLate;
}

static VOID TestWokenForNothing(VOID)
{
    OnWait = Wake;
    CHECK(Submit(0));
    StartAll();
    CHECK(Ran == 2);
    CHECK(Threads == 1);
    Reset();
}

static VOID TestNoThread(VOID)
{
    FailCreate = 1;
    CHECK(!Submit(0));
    CHECK(Alive == 0);
    FailCreate = 0;
    CHECK(Submit(1));
    StartAll();
    CHECK(Ran == 1);
    Reset();
}

/* no more than SMBC_WORKERS_IDLE threads wait for work */
static VOID StartMore(VOID)
{
    StartAll();
}

static VOID TestIdleLimit(VOID)
{
    int i;

    for (i = 0; i < SMBC_WORKERS_IDLE + 5; i++)
        CHECK(Submit(i));
    CHECK(Threads == SMBC_WORKERS_IDLE + 5);
    OnWait = StartMore;
    WaitResult = FALSE;
    StartAll();
    CHECK(Ran == SMBC_WORKERS_IDLE + 5);
    CHECK(Waits == SMBC_WORKERS_IDLE);
    Reset();
}

static VOID Stop(VOID)
{
    SmbcWorkersStop();
    OnWait = NULL;
}

static VOID TestStop(VOID)
{
    OnWait = Stop;
    CHECK(Submit(0));
    StartAll();
    CHECK(Waits == 1);
    CHECK(Wakes == 1);
    CHECK(Submit(1));
    StartAll();
    CHECK(Ran == 2);
    CHECK(Waits == 1);
    Reset();
}

int main(void)
{
    WaitResult = TRUE;
    TestReuse();
    TestBusy();
    TestTwoForOne();
    TestLate();
    TestWokenForNothing();
    TestNoThread();
    TestIdleLimit();
    TestStop();
    return HOST_CHECK_DONE();
}
