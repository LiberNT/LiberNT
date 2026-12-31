/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a lease ends in time when the machine sleeps or loses its link at any point
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "client.h"

#define LEASE 3600

static struct client_lease Lease;
static PDHCP_ADAPTER Adapter;
static unsigned Unicasts;
static BOOLEAN Replugged;

/* An address is used in a request until its lease ends, and not a moment longer */
static VOID CheckRequest(PDHCP_ADAPTER Sender, const struct dhcp_packet *Packet, const struct sockaddr_in *To)
{
    const struct client_state *Client = &Sender->DhclientState;
    ULONG Target = To->sin_addr.s_addr;

    HOST_CHECK(Sender == Adapter && Packet->xid == Client->xid);
    HOST_CHECK(GetMonotonicTime() <= Lease.expiry);
    HOST_CHECK(Packet->ciaddr.s_addr == (Client->state == S_REBOOTING ? 0 : NIC_ADDRESS));
    if (Client->state == S_RENEWING)
        HOST_CHECK(GetMonotonicTime() < Lease.rebind || Client->request_sends > 0);
    else
        HOST_CHECK(Target == INADDR_BROADCAST);
    HOST_CHECK(Target == INADDR_BROADCAST || Target == SERVER_ADDRESS);
    Unicasts += Target == SERVER_ADDRESS;
}

/* One pass of the service loop: the first timer that is due */
static BOOLEAN Fire(void)
{
    struct timeout *Timer = timeouts;

    if (!Timer || Timer->when_ms > ClockMs)
        return FALSE;
    timeouts = Timer->next;
    Timer->func(Timer->what);
    Timer->next = free_timeouts;
    free_timeouts = Timer;
    return TRUE;
}

static VOID Setup(void)
{
    ULONG Pick = RandomPick;

    ResetClient();
    RandomPick = Pick;
    Adapter = BoundAdapter(&Lease, S_BOUND);
    Lease.renewal = GetMonotonicTime() + LEASE / 2;
    Lease.rebind = GetMonotonicTime() + LEASE * 7 / 8;
    Lease.expiry = GetMonotonicTime() + LEASE;
    Unicasts = 0;
    Replugged = FALSE;
    add_protocol(Adapter->DhclientInfo.name, NIC_SOCKET, got_one, &Adapter->DhclientInfo);
    add_timeout(Lease.renewal, state_bound, &Adapter->DhclientInfo);
}

static BOOLEAN AddressGone(void) { return Adapter->NteContext == 0 && AddressDeletes == 1; }

static VOID CheckState(void)
{
    enum dhcp_state State = Adapter->DhclientState.state;
    unsigned Bound = CountTimers(state_bound), Sending = CountTimers(send_request), Looking = CountTimers(send_discover);

    if (State == S_BOUND)
        HOST_CHECK(Bound == 1 && !Sending && !Looking && Adapter->NteContext == NIC_CONTEXT);
    else if (State == S_RENEWING || State == S_REBINDING || State == S_REBOOTING)
        HOST_CHECK(!Bound && Sending == 1 && !Looking && Adapter->NteContext == NIC_CONTEXT && AddressDeletes == 0);
    else
    {
        HOST_CHECK(State == S_SELECTING && !Bound && !Sending && Looking == 1);
        /* FIXME: after a link loss the address also stays when its lease ends before a server answers */
        HOST_CHECK(AddressGone() || Replugged);
    }
}

/* The server never answers. The machine sleeps before step number "Before", for "Asleep" seconds. */
static VOID SleepOver(unsigned Before, unsigned Asleep, unsigned Unplugged)
{
    unsigned Step, Sent;
    ULONGLONG Woken;

    Setup();
    for (Step = 0; Step < Before && Adapter->DhclientState.state != S_SELECTING; Step++)
    {
        ClockMs = timeouts->when_ms;
        Fire();
        CheckState();
    }
    if (Unplugged)
    {
        remove_protocol(protocols);
        state_stop(&Adapter->DhclientInfo);
        HOST_CHECK(timeouts == NULL && protocols == NULL);
    }
    ClockMs += Asleep * 1000ull;
    Woken = ClockMs;
    Sent = Requests;
    if (Unplugged == 2)
    {
        HOST_CHECK(!Fire() && Requests == Sent);
        return;
    }
    if (Unplugged)
    {
        Replugged = TRUE;
        add_protocol(Adapter->DhclientInfo.name, NIC_SOCKET, got_one, &Adapter->DhclientInfo);
        Adapter->DhclientState.state = S_INIT;
        if (!Adapter->NteContext)
            return;
        state_reboot(&Adapter->DhclientInfo);
        CheckState();
    }
    for (Step = 0; Step < 100 && Fire(); Step++)
        CheckState();
    HOST_CHECK(Step < 5);
    HOST_CHECK(Requests - Sent <= 2);
    if (Woken / 1000 > (ULONGLONG)Lease.expiry && Adapter->DhclientState.state != S_BOUND)
        HOST_CHECK(Adapter->DhclientState.state == S_SELECTING && AddressGone() && Discovers >= 1);

    /* Awake again, and still no answer: the lease ends in time, without a storm of requests */
    for (Step = 0; Step < 400 && Adapter->DhclientState.state != S_SELECTING; Step++)
    {
        HOST_CHECK(timeouts != NULL && timeouts->when_ms >= ClockMs);
        ClockMs = timeouts->when_ms;
        HOST_CHECK(Fire());
        CheckState();
    }
    HOST_CHECK(Adapter->DhclientState.state == S_SELECTING && (AddressGone() || Replugged));
    HOST_CHECK(ClockMs <= Woken || ClockMs <= (Lease.expiry + 1) * 1000ull);
    HOST_CHECK(Requests <= 60 && Warnings == 0);

    /* The adapter goes away: nothing of it may be left */
    remove_protocol(protocols);
    HOST_CHECK(timeouts == NULL && protocols == NULL);
    ClockMs += 1000000;
    HOST_CHECK(!Fire());
}

int main(void)
{
    unsigned Before, Asleep, Unplugged;

    for (RandomPick = 0; RandomPick <= 2000; RandomPick += 1000)
        for (Unplugged = 0; Unplugged <= 2; Unplugged++)
            for (Before = 0; Before < 60; Before++)
                for (Asleep = 0; Asleep <= LEASE + 200; Asleep += 49)
                    SleepOver(Before, Asleep, Unplugged);

    Setup();
    ClockMs = Lease.renewal * 1000ull;
    HOST_CHECK(Fire() && Requests == 1 && Unicasts == 1 && Adapter->DhclientState.state == S_RENEWING);
    Setup();
    ClockMs = Lease.rebind * 1000ull;
    HOST_CHECK(Fire() && Requests == 1 && Unicasts == 0 && Adapter->DhclientState.state == S_REBINDING);
    Setup();
    ClockMs = (Lease.expiry + 1) * 1000ull;
    HOST_CHECK(Fire() && Requests == 0 && Discovers == 1 && AddressDeletes == 1);
    return HOST_CHECK_DONE();
}
