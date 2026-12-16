/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     A page that was told to hold its timers is always woken when the message chain is over
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include "messagegate.h"

#include <cstdio>

struct EVENT
{
    int Set = 0;
    int Handles = 1;
};

static int Failures;
static bool DuplicateFails;

#define CHECK(Condition)                                                                                               \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!(Condition))                                                                                              \
        {                                                                                                              \
            fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #Condition);                                            \
            Failures++;                                                                                                \
        }                                                                                                              \
    } while (0)

void
AcquireSRWLockExclusive(SRWLOCK *Lock)
{
    CHECK(!Lock->Held);
    Lock->Held = 1;
}

void
ReleaseSRWLockExclusive(SRWLOCK *Lock)
{
    CHECK(Lock->Held);
    Lock->Held = 0;
}

HANDLE
GetCurrentProcess()
{
    return nullptr;
}

BOOL
DuplicateHandle(HANDLE, HANDLE Source, HANDLE, HANDLE *Target, DWORD, BOOL, DWORD)
{
    if (DuplicateFails)
        return 0;
    Source->Handles++;
    *Target = Source;
    return 1;
}

BOOL
SetEvent(HANDLE Event)
{
    Event->Set++;
    return 1;
}

BOOL
CloseHandle(HANDLE Event)
{
    Event->Handles--;
    return 1;
}

/* The timers are looked at, the chain starts, the page works out its wait, the chain ends */
static void
TestChainStartsBeforeWait()
{
    lntweb::MessageGate Gate;
    EVENT Wake;
    int Page = 0, Other = 0;

    CHECK(!Gate.Holds(&Page, &Wake));
    Gate.Posted(&Other);
    CHECK(Gate.Holds(&Page, &Wake));
    Gate.Handled(&Other, 1, true);
    CHECK(!Wake.Set);
    Gate.Handled(&Other, 0, false);
    CHECK(Wake.Set == 1);
    CHECK(Wake.Handles == 1);
    CHECK(!Gate.Holds(&Page, &Wake));
}

static void
TestAskedTwice()
{
    lntweb::MessageGate Gate;
    EVENT Wake;
    int Page = 0, Other = 0;

    Gate.Posted(&Other);
    CHECK(Gate.Holds(&Page, &Wake));
    CHECK(Gate.Holds(&Page, &Wake));
    CHECK(Wake.Handles == 2);
    Gate.Handled(&Other, 1, false);
    CHECK(Wake.Set == 1);
    CHECK(Wake.Handles == 1);
}

static void
TestPageLeaves()
{
    lntweb::MessageGate Gate;
    EVENT Wake, OtherWake;
    int Page = 0, Other = 0;

    Gate.Posted(&Other);
    CHECK(Gate.Holds(&Page, &Wake));
    CHECK(Gate.Holds(&Other, &OtherWake));
    Gate.Remove(&Other);
    CHECK(Wake.Set == 1);
    CHECK(Wake.Handles == 1);
    CHECK(OtherWake.Set == 0);
    CHECK(OtherWake.Handles == 1);

    Gate.Posted(&Other);
    CHECK(Gate.Holds(&Page, &Wake));
    Gate.Remove(&Page);
    CHECK(Wake.Handles == 1);
    Gate.Handled(&Other, 1, false);
    CHECK(Wake.Set == 1);
}

static void
TestNoHandle()
{
    lntweb::MessageGate Gate;
    EVENT Wake;
    int Page = 0, Other = 0;

    Gate.Posted(&Other);
    DuplicateFails = true;
    CHECK(!Gate.Holds(&Page, &Wake));
    DuplicateFails = false;
    CHECK(Gate.Holds(&Page, &Wake));
    Gate.Handled(&Other, 1, false);
    CHECK(Wake.Set == 1);
}

/* The messages of a page that waits in a dialog are not delivered: the timers of the others go on */
static void
TestPageInDialog()
{
    lntweb::MessageGate Gate;
    EVENT Wake;
    int Page = 0, Other = 0;

    Gate.Posted(&Other);
    CHECK(Gate.Holds(&Page, &Wake));
    Gate.Suspend(&Other, true);
    CHECK(Wake.Set == 1);
    CHECK(Wake.Handles == 1);
    CHECK(!Gate.Holds(&Page, &Wake));
    Gate.Suspend(&Other, false);
    CHECK(Gate.Holds(&Page, &Wake));
    Gate.Delivered(&Other);
    CHECK(Wake.Set == 2);
    CHECK(Wake.Handles == 1);
    CHECK(!Gate.Holds(&Page, &Wake));

    Gate.Suspend(&Other, true);
    Gate.Posted(&Other);
    CHECK(!Gate.Holds(&Page, &Wake));
    Gate.Remove(&Other);
    Gate.Posted(&Other);
    CHECK(Gate.Holds(&Page, &Wake));
    Gate.Remove(&Page);
}

static void
TestDeliveredOneByOne()
{
    lntweb::MessageGate Gate;
    EVENT Wake;
    int Page = 0, Other = 0;

    Gate.Posted(&Other);
    Gate.Posted(&Other);
    Gate.Delivered(&Other);
    CHECK(Gate.Holds(&Page, &Wake));
    Gate.Delivered(&Other);
    CHECK(Wake.Set == 1);
}

/* The second page is ready first, but its message was sent after the one of the first page */
static void
TestTurns()
{
    lntweb::MessageGate Gate;
    EVENT FirstWake, SecondWake, ThirdWake;
    int First = 0, Second = 0, Third = 0;

    CHECK(Gate.Turn(&First, &FirstWake));
    Gate.Queued(&First, 1);
    Gate.Queued(&Second, 1);
    Gate.Queued(&First, 1);
    Gate.Queued(&Third, 2);
    CHECK(!Gate.Turn(&Second, &SecondWake));
    CHECK(!Gate.Turn(&Second, &SecondWake));
    CHECK(SecondWake.Handles == 2);
    CHECK(Gate.Turn(&Third, &ThirdWake));
    CHECK(Gate.Turn(&First, &FirstWake));
    Gate.Sent(&First);
    CHECK(SecondWake.Set == 1 && SecondWake.Handles == 1);
    CHECK(Gate.Turn(&Second, &SecondWake));
    Gate.Sent(&Second);

    /* a message that joins a delivery that is on its way has no turn of its own left */
    Gate.Queued(&First, 1);
    Gate.Queued(&Second, 1);
    CHECK(!Gate.Turn(&Second, &SecondWake));
    Gate.Handled(&First, 1, true);
    CHECK(SecondWake.Set == 2 && SecondWake.Handles == 1);
    CHECK(Gate.Turn(&Second, &SecondWake));
    Gate.Handled(&First, 0, false);

    Gate.Queued(&First, 1);
    CHECK(!Gate.Turn(&First, &FirstWake));
    Gate.Suspend(&Second, true);
    CHECK(FirstWake.Set == 1 && FirstWake.Handles == 1);
    CHECK(Gate.Turn(&First, &FirstWake));
    Gate.Suspend(&Second, false);
    CHECK(!Gate.Turn(&First, &FirstWake));
    Gate.Remove(&Second);
    CHECK(FirstWake.Set == 2 && FirstWake.Handles == 1);
    CHECK(Gate.Turn(&First, &FirstWake));

    Gate.Queued(&Second, 1);
    CHECK(!Gate.Turn(&Second, &SecondWake));
    Gate.Remove(&Second);
    CHECK(SecondWake.Handles == 1);
}

int
main()
{
    TestChainStartsBeforeWait();
    TestAskedTwice();
    TestPageLeaves();
    TestNoHandle();
    TestPageInDialog();
    TestDeliveredOneByOne();
    TestTurns();
    return Failures != 0;
}
