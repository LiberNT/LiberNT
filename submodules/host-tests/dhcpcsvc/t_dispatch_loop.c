/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that the service loop reads packets and stops however many timers are due
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "client.h"

static unsigned TimerRuns, TimerCost;

static VOID CheckRequest(PDHCP_ADAPTER Adapter, const struct dhcp_packet *Packet, const struct sockaddr_in *To)
{
    (void)Adapter;
    (void)Packet;
    (void)To;
    HOST_CHECK_MSG(FALSE, "the loop alone sends nothing");
}

/* Like the timer that looks for an address of the adapter: due again 500 ms after it began, whatever it took */
static void Watch(void *Context)
{
    ULONGLONG Begin = ClockMs;

    HOST_CHECK(LockDepth == 1);
    if (++TimerRuns > 40)
        longjmp(Escape, ESCAPE_LIMIT);
    ClockMs += TimerCost;
    add_timeout_ms(Begin + 500, Watch, Context);
}

static int Run(unsigned Timers, unsigned Cost, int Packet, int Stop)
{
    static struct client_lease Lease;
    PDHCP_ADAPTER Adapter;
    unsigned Index;
    int Escaped;

    ResetClient();
    Adapter = BoundAdapter(&Lease, S_BOUND);
    add_protocol(Adapter->DhclientInfo.name, NIC_SOCKET, got_one, &Adapter->DhclientInfo);
    TimerRuns = 0;
    TimerCost = Cost;
    PacketEvent = Packet;
    StopEvent = Stop;
    for (Index = 0; Index < Timers; Index++)
        add_timeout_ms(ClockMs + Index, Watch, (void *)(ULONG_PTR)(Index + 1));
    Escaped = setjmp(Escape);
    if (!Escaped)
    {
        dispatch(&StopEvent);
        HOST_CHECK(LockDepth == 0);
    }
    return Escaped;
}

int main(void)
{
    unsigned Timers, Cost;

    for (Timers = 1; Timers <= 4; Timers++)
    {
        for (Cost = 0; Cost <= 700; Cost += 100)
        {
            HOST_CHECK(Run(Timers, Cost, 1, 0) == 0);
            HOST_CHECK(Reads == 1 && TimerRuns <= 2 && LockReleases >= TimerRuns);

            HOST_CHECK(Run(Timers, Cost, 0, 1) == 0);
            HOST_CHECK(Reads == 0 && TimerRuns <= 1);
        }
    }

    /* Every due timer still runs, and an idle service waits exactly until the next one */
    HOST_CHECK(Run(3, 0, 0, 0) == ESCAPE_LIMIT);
    HOST_CHECK(TimerRuns == 41 && ClockMs == 1000000 + 13 * 500 + 1 && LastWait <= 499);

    HOST_CHECK(Run(0, 0, 0, 0) == ESCAPE_IDLE);
    HOST_CHECK(Waits == 1 && LastWait == INFINITE);
    return HOST_CHECK_DONE();
}
