/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     States an NDIS Poll object moves through between a request and the end of polling
 * COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
 */

#include <ntddk.h>
#include "drivers/network/ndis/include/ndis6_poll.h"
#include <hostrt.h>

static void
TestRequest(void)
{
    LONG State;

    HOST_CHECK(Ndis6PollCoreRequest(NDIS6_POLL_IDLE, &State) && State == NDIS6_POLL_QUEUED);
    HOST_CHECK(!Ndis6PollCoreRequest(NDIS6_POLL_QUEUED, &State) && State == NDIS6_POLL_QUEUED);
    HOST_CHECK(!Ndis6PollCoreRequest(NDIS6_POLL_RUNNING, &State) && State == NDIS6_POLL_RERUN);
    HOST_CHECK(!Ndis6PollCoreRequest(NDIS6_POLL_RERUN, &State) && State == NDIS6_POLL_RERUN);
}

static void
TestFinish(void)
{
    LONG State;

    HOST_CHECK(!Ndis6PollCoreFinish(NDIS6_POLL_RUNNING, &State) && State == NDIS6_POLL_IDLE);
    HOST_CHECK(Ndis6PollCoreFinish(NDIS6_POLL_RERUN, &State) && State == NDIS6_POLL_RUNNING);
}

static void
TestProgress(void)
{
    HOST_CHECK(!Ndis6PollCoreMadeProgress(0, 0));
    HOST_CHECK(Ndis6PollCoreMadeProgress(1, 0));
    HOST_CHECK(Ndis6PollCoreMadeProgress(0, 1));
    HOST_CHECK(Ndis6PollCoreMadeProgress(NDIS6_POLL_MAX_NBLS, NDIS6_POLL_MAX_NBLS));
}

static void
TestInterruptDuringPoll(void)
{
    LONG State = NDIS6_POLL_IDLE, Next;
    ULONG Queued = 0;

    if (Ndis6PollCoreRequest(State, &Next))
        Queued++;
    State = Next;
    HOST_CHECK(Queued == 1 && State == NDIS6_POLL_QUEUED);

    State = NDIS6_POLL_RUNNING;
    if (Ndis6PollCoreRequest(State, &Next))
        Queued++;
    State = Next;
    if (Ndis6PollCoreRequest(State, &Next))
        Queued++;
    State = Next;
    HOST_CHECK(Queued == 1 && State == NDIS6_POLL_RERUN);

    HOST_CHECK(Ndis6PollCoreFinish(State, &Next));
    State = Next;
    HOST_CHECK(State == NDIS6_POLL_RUNNING);
    HOST_CHECK(!Ndis6PollCoreFinish(State, &Next));
    State = Next;
    HOST_CHECK(State == NDIS6_POLL_IDLE);

    if (Ndis6PollCoreRequest(State, &Next))
        Queued++;
    HOST_CHECK(Queued == 2 && Next == NDIS6_POLL_QUEUED);
}

int
main(void)
{
    TestRequest();
    TestFinish();
    TestProgress();
    TestInterruptDuringPoll();
    return HOST_CHECK_DONE();
}
