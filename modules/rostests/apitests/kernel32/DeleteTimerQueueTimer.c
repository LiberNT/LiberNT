/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test the result of deleting a timer without a completion event
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "precomp.h"

#define NEVER_DUE (24 * 60 * 60 * 1000)

typedef struct _CALLBACK_EVENTS
{
    HANDLE Entered;
    HANDLE Release;
} CALLBACK_EVENTS, *PCALLBACK_EVENTS;

static VOID CALLBACK
BlockedCallback(PVOID Parameter, BOOLEAN Fired)
{
    PCALLBACK_EVENTS Events = Parameter;

    SetEvent(Events->Entered);
    WaitForSingleObject(Events->Release, INFINITE);
}

static VOID CALLBACK
SignalCallback(PVOID Parameter, BOOLEAN Fired)
{
    SetEvent(Parameter);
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
TestFinished(VOID)
{
    HANDLE Queue, First = NULL, Second = NULL, Ran[2];
    BOOL Result;

    Ran[0] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Ran[1] = CreateEventW(NULL, TRUE, FALSE, NULL);
    Queue = CreateTimerQueue();
    ok(Ran[0] && Ran[1] && Queue, "creating the queue failed with %lu\n", GetLastError());
    Result = CreateTimerQueueTimer(&First, Queue, SignalCallback, Ran[0], 0, 0, WT_EXECUTEINTIMERTHREAD | WT_EXECUTEONLYONCE);
    ok(Result, "CreateTimerQueueTimer failed with %lu\n", GetLastError());
    if (Result)
    {
        WaitForSingleObject(Ran[0], INFINITE);
        Result = CreateTimerQueueTimer(&Second, Queue, SignalCallback, Ran[1], 0, 0, WT_EXECUTEINTIMERTHREAD | WT_EXECUTEONLYONCE);
        ok(Result, "CreateTimerQueueTimer failed with %lu\n", GetLastError());
        if (Result)
        {
            WaitForSingleObject(Ran[1], INFINITE);
            DeleteIdleTimer(Queue, First);
        }
    }
    ok(DeleteTimerQueueEx(Queue, INVALID_HANDLE_VALUE), "DeleteTimerQueueEx failed with %lu\n", GetLastError());
    CloseHandle(Ran[0]);
    CloseHandle(Ran[1]);
}

static VOID
TestRunning(VOID)
{
    CALLBACK_EVENTS Events;
    HANDLE Queue, Timer = NULL;
    BOOL Result;

    Events.Entered = CreateEventW(NULL, TRUE, FALSE, NULL);
    Events.Release = CreateEventW(NULL, TRUE, FALSE, NULL);
    Queue = CreateTimerQueue();
    ok(Events.Entered && Events.Release && Queue, "creating the queue failed with %lu\n", GetLastError());
    Result = CreateTimerQueueTimer(&Timer, Queue, BlockedCallback, &Events, 0, 0, WT_EXECUTEONLYONCE);
    ok(Result, "CreateTimerQueueTimer failed with %lu\n", GetLastError());
    if (Result)
    {
        WaitForSingleObject(Events.Entered, INFINITE);
        SetLastError(0xdeadbeef);
        Result = DeleteTimerQueueTimer(Queue, Timer, NULL);
        ok(!Result, "deleting a timer with a running callback succeeded\n");
        ok(GetLastError() == ERROR_IO_PENDING, "deleting a timer with a running callback set error %lu\n", GetLastError());
        SetEvent(Events.Release);
    }
    ok(DeleteTimerQueueEx(Queue, INVALID_HANDLE_VALUE), "DeleteTimerQueueEx failed with %lu\n", GetLastError());
    CloseHandle(Events.Entered);
    CloseHandle(Events.Release);
}

START_TEST(DeleteTimerQueueTimer)
{
    HANDLE Queue;

    TestNeverFired(NULL);
    TestNeverFired(NULL);
    Queue = CreateTimerQueue();
    ok(Queue != NULL, "CreateTimerQueue failed with %lu\n", GetLastError());
    TestNeverFired(Queue);
    ok(DeleteTimerQueueEx(Queue, INVALID_HANDLE_VALUE), "DeleteTimerQueueEx failed with %lu\n", GetLastError());
    TestFinished();
    TestRunning();
}
