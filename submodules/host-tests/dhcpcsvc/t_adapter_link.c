/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a lease, its address and its route survive a link loss and are requested again
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "client.h"

static struct client_lease Lease;

static VOID CheckRequest(PDHCP_ADAPTER Adapter, const struct dhcp_packet *Packet, const struct sockaddr_in *To)
{
    const unsigned char *Wanted = PacketOption(Packet, DHO_DHCP_REQUESTED_ADDRESS);

    HOST_CHECK(Adapter->DhclientState.state == S_REBOOTING && Packet->ciaddr.s_addr == 0);
    HOST_CHECK(Wanted && !memcmp(Wanted, Lease.address.iabuf, 4) && To->sin_addr.s_addr == INADDR_BROADCAST);
}

static PDHCP_ADAPTER Setup(enum dhcp_state State)
{
    PDHCP_ADAPTER Adapter;

    ResetClient();
    Adapter = BoundAdapter(&Lease, State);
    Lease.expiry = Lease.renewal = Lease.rebind = GetMonotonicTime() + 3600;
    Adapter->RouterMib.dwForwardNextHop = SERVER_ADDRESS;
    Adapter->RouterMib.dwForwardIfIndex = NIC_INDEX;
    add_protocol(Adapter->DhclientInfo.name, NIC_SOCKET, got_one, &Adapter->DhclientInfo);
    add_timeout(Lease.renewal, state_bound, &Adapter->DhclientInfo);
    return Adapter;
}

static VOID CheckKept(PDHCP_ADAPTER Adapter)
{
    HOST_CHECK(AdapterGetFirst() == Adapter);
    HOST_CHECK(AddressDeletes == 0 && RouteDeletes == 0);
    HOST_CHECK(Adapter->NteContext == NIC_CONTEXT);
    HOST_CHECK(Adapter->RouterMib.dwForwardNextHop == SERVER_ADDRESS);
}

int main(void)
{
    MIB_IFROW Down, Up;
    PDHCP_ADAPTER Adapter;
    int State;

    for (State = S_SELECTING; State < S_STATIC; State++)
    {
        Adapter = Setup(State);
        Up = Down = Nic;
        Down.dwOperStatus = IF_OPER_STATUS_DISCONNECTED;
        ApiLock();

        AdapterLinkUpdate(Adapter, &Down);
        CheckKept(Adapter);
        HOST_CHECK(protocols == NULL && timeouts == NULL && Adapter->MediaDisconnected);
        HOST_CHECK(Requests == 0 && Discovers == 0 && LeaseSignals == 1);

        AdapterLinkUpdate(Adapter, &Down);
        CheckKept(Adapter);
        HOST_CHECK(LeaseSignals == 1);

        AdapterLinkUpdate(Adapter, &Up);
        CheckKept(Adapter);
        HOST_CHECK(find_protocol_by_adapter(&Adapter->DhclientInfo) != NULL && !Adapter->MediaDisconnected);
        HOST_CHECK(Requests == 1 && Discovers == 0 && AdapterSignals == 1 && CountTimers(send_request) == 1);

        AdapterLinkUpdate(Adapter, &Up);
        CheckKept(Adapter);
        HOST_CHECK(protocols && protocols->next == NULL && Requests == 1 && Discovers == 0);
        ApiUnlock();
    }

    Adapter = Setup(S_BOUND);
    ApiLock();
    AdapterLinkUpdate(Adapter, &Up);
    CheckKept(Adapter);
    HOST_CHECK(protocols && protocols->next == NULL && Requests == 0 && Discovers == 0);

    AppliedAddress = "0.0.0.0";
    AdapterLinkUpdate(Adapter, &Up);
    HOST_CHECK(protocols && protocols->next == NULL && Requests == 0 && Discovers == 1);
    ApiUnlock();

    /* A link loss before the protocol was added: the timers go all the same */
    Adapter = Setup(S_SELECTING);
    remove_protocol(protocols);
    add_timeout_ms(1, send_discover, &Adapter->DhclientInfo);
    add_timeout_ms(2, discover_panic, &Adapter->DhclientInfo);
    add_timeout_ms(3, send_request, &Adapter->DhclientInfo);
    add_timeout_ms(4, state_selecting, &Adapter->DhclientInfo);
    add_timeout_ms(5, state_bound, &Adapter->DhclientInfo);
    add_timeout_ms(6, apipa_check, &Adapter->DhclientInfo);
    add_timeout_ms(7, apipa_watch, &Adapter->DhclientInfo);
    add_timeout_ms(8, apipa_watch, &Nic);
    ApiLock();
    AdapterLinkUpdate(Adapter, &Down);
    ApiUnlock();
    HOST_CHECK(timeouts && timeouts->what == &Nic && timeouts->next == NULL);

    Adapter = Setup(S_STATIC);
    remove_protocol(protocols);
    ApiLock();
    AdapterLinkUpdate(Adapter, &Down);
    HOST_CHECK(AdapterGetFirst() == NULL && LeaseSignals == 1);
    HOST_CHECK(AddressDeletes == 0 && RouteDeletes == 0);
    ApiUnlock();
    return HOST_CHECK_DONE();
}
