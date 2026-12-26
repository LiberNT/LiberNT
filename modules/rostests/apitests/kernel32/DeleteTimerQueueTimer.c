/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the result of deleting a timer without a completion event
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NEVER_DUE (24 * 60 * 60 * 1000)

typedef enum _SETUP_STEP
{
    StepFirstEvent,
    StepSecondEvent,
    StepQueue,
    StepNone
} SETUP_STEP;

typedef struct _FIXTURE
{
    HANDLE Events[2];
    HANDLE Queue;
} FIXTURE, *PFIXTURE;

static VOID CALLBACK
BlockedCallback(PVOID Parameter, BOOLEAN Fired)
{
    PFIXTURE Fixture = Parameter;

    SetEvent(Fixture->Events[0]);
    WaitForSingleObject(Fixture->Events[1], INFINITE);
}

static VOID CALLBACK
SignalCallback(PVOID Parameter, BOOLEAN Fired)
{
    SetEvent(Parameter);
}

/* A callback may still use the events when the queue was not drained, so they stay open then */
static VOID
CloseFixture(PFIXTURE Fixture)
{
    BOOL Result;
    ULONG i;

    if (Fixture->Events[1])
        SetEvent(Fixture->Events[1]);
    if (Fixture->Queue)
    {
        Result = DeleteTimerQueueEx(Fixture->Queue, INVALID_HANDLE_VALUE);
        ok(Result, "DeleteTimerQueueEx failed with %lu\n", GetLastError());
        if (!Result)
            return;
    }
    for (i = 0; i < ARRAYSIZE(Fixture->Events); i++)
    {
        if (Fixture->Events[i])
            CloseHandle(Fixture->Events[i]);
    }
    ZeroMemory(Fixture, sizeof(*Fixture));
}

static BOOL
CreateFixture(PFIXTURE Fixture, SETUP_STEP FailingStep)
{
    BOOL Result;

    Fixture->Events[0] = FailingStep == StepFirstEvent ? NULL : CreateEventW(NULL, TRUE, FALSE, NULL);
    Fixture->Events[1] = FailingStep == StepSecondEvent ? NULL : CreateEventW(NULL, TRUE, FALSE, NULL);
    Fixture->Queue = FailingStep == StepQueue ? NULL : CreateTimerQueue();
    Result = Fixture->Events[0] && Fixture->Events[1] && Fixture->Queue;
    ok(Result == (FailingStep == StepNone), "setup with failing step %d returned %d\n", FailingStep, Result);
    if (!Result)
        CloseFixture(Fixture);
    return Result;
}

static BOOL
WaitForEvent(HANDLE Event)
{
    DWORD Result = WaitForSingleObject(Event, INFINITE);

    ok(Result == WAIT_OBJECT_0, "the wait returned %lu, error %lu\n", Result, GetLastError());
    return Result == WAIT_OBJECT_0;
}

static VOID
DeleteIdleTimer(HANDLE Queue, HANDLE Timer)
{
    BOOL Result;

    SetLastError(0xdeadbeef);
    Result = DeleteTimerQueueTimer(Queue, Timer, NULL);
    ok(Result, "deleting an idle timer failed with %lu\n", GetLastError());
    ok(GetLastError() == 0xdeadbeef, "the last error changed to %lu\n", GetLastError());
}

static VOID
TestNeverFired(HANDLE Queue)
{
    HANDLE Timer = NULL;
    BOOL Result;

    Result = CreateTimerQueueTimer(&Timer, Queue, SignalCallback, NULL, NEVER_DUE, 0, WT_EXECUTEONLYONCE);
    ok(Result, "CreateTimerQueueTimer failed with %lu\n", GetLastError());
    if (Result)
        DeleteIdleTimer(Queue, Timer);
}

/* The timer thread finishes with the first timer before it runs the callback of the second one */
static VOID
TestFinished(SETUP_STEP FailingStep)
{
    static FIXTURE Fixture;
    HANDLE First = NULL, Second = NULL;
    BOOL Result;

    if (!CreateFixture(&Fixture, FailingStep))
        return;
    Result = CreateTimerQueueTimer(&First, Fixture.Queue, SignalCallback, Fixture.Events[0], 0, 0,
                                   WT_EXECUTEINTIMERTHREAD | WT_EXECUTEONLYONCE);
    ok(Result, "CreateTimerQueueTimer failed with %lu\n", GetLastError());
    if (Result && WaitForEvent(Fixture.Events[0]))
    {
        Result = CreateTimerQueueTimer(&Second, Fixture.Queue, SignalCallback, Fixture.Events[1], 0, 0,
                                       WT_EXECUTEINTIMERTHREAD | WT_EXECUTEONLYONCE);
        ok(Result, "CreateTimerQueueTimer failed with %lu\n", GetLastError());
        if (Result && WaitForEvent(Fixture.Events[1]))
            DeleteIdleTimer(Fixture.Queue, First);
    }
    CloseFixture(&Fixture);
}

static VOID
TestRunning(SETUP_STEP FailingStep)
{
    static FIXTURE Fixture;
    HANDLE Timer = NULL;
    BOOL Result;

    if (!CreateFixture(&Fixture, FailingStep))
        return;
    Result = CreateTimerQueueTimer(&Timer, Fixture.Queue, BlockedCallback, &Fixture, 0, 0, WT_EXECUTEONLYONCE);
    ok(Result, "CreateTimerQueueTimer failed with %lu\n", GetLastError());
    if (Result && WaitForEvent(Fixture.Events[0]))
    {
        SetLastError(0xdeadbeef);
        Result = DeleteTimerQueueTimer(Fixture.Queue, Timer, NULL);
        ok(!Result, "deleting a timer with a running callback succeeded\n");
        ok(GetLastError() == ERROR_IO_PENDING, "deleting a timer with a running callback set error %lu\n", GetLastError());
    }
    CloseFixture(&Fixture);
}

START_TEST(DeleteTimerQueueTimer)
{
    SETUP_STEP Step;
    HANDLE Queue;

    TestNeverFired(NULL);
    TestNeverFired(NULL);
    Queue = CreateTimerQueue();
    ok(Queue != NULL, "CreateTimerQueue failed with %lu\n", GetLastError());
    if (Queue)
    {
        TestNeverFired(Queue);
        ok(DeleteTimerQueueEx(Queue, INVALID_HANDLE_VALUE), "DeleteTimerQueueEx failed with %lu\n", GetLastError());
    }
    for (Step = StepFirstEvent; Step <= StepNone; Step++)
    {
        TestFinished(Step);
        TestRunning(Step);
    }
}
