/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a new adapter is listed and read from before its first DISCOVER goes out
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "client.h"

static VOID CheckRequest(PDHCP_ADAPTER Adapter, const struct dhcp_packet *Packet, const struct sockaddr_in *To)
{
    (void)Adapter;
    (void)Packet;
    (void)To;
    HOST_CHECK_MSG(FALSE, "a new adapter has no lease to request");
}

static VOID Discover(DWORD Enabled, DWORD Type, DWORD Operational, unsigned Passes)
{
    BOOLEAN Added = Operational == IF_OPER_STATUS_OPERATIONAL && Type != MIB_IF_TYPE_LOOPBACK;
    BOOLEAN Dynamic = Added && Enabled;
    PDHCP_ADAPTER Adapter;

    ResetClient();
    DhcpEnabledValue = Enabled;
    Nic.dwType = Type;
    Nic.dwOperStatus = Operational;
    while (Passes--)
    {
        StopEvent = 1;
        AdapterDiscoveryThread(&StopEvent);
    }
    HOST_CHECK(LockDepth == 0);
    HOST_CHECK(Discovers == Dynamic && Requests == 0);
    HOST_CHECK(AdapterSignals == Added);
    Adapter = AdapterGetFirst();
    HOST_CHECK((Adapter != NULL) == Added);
    if (!Adapter)
        return;
    HOST_CHECK(AdapterGetNext(Adapter) == NULL && AdapterFindIndex(NIC_INDEX) == Adapter);
    HOST_CHECK(!strcmp(Adapter->DhclientInfo.name, NIC_NAME));
    HOST_CHECK((find_protocol_by_adapter(&Adapter->DhclientInfo) != NULL) == Dynamic);
    HOST_CHECK(Adapter->DhclientState.state == (Dynamic ? S_SELECTING : S_STATIC));
    HOST_CHECK(Adapter->DhclientState.discover_cycle == 0);
    HOST_CHECK(CountTimers(send_discover) == Dynamic);
}

int main(void)
{
    Discover(1, MIB_IF_TYPE_ETHERNET, IF_OPER_STATUS_OPERATIONAL, 1);
    Discover(1, MIB_IF_TYPE_ETHERNET, IF_OPER_STATUS_OPERATIONAL, 3);
    Discover(1, IF_TYPE_IEEE80211, IF_OPER_STATUS_OPERATIONAL, 1);
    Discover(0, MIB_IF_TYPE_ETHERNET, IF_OPER_STATUS_OPERATIONAL, 1);
    Discover(1, MIB_IF_TYPE_ETHERNET, IF_OPER_STATUS_DISCONNECTED, 1);
    Discover(1, MIB_IF_TYPE_LOOPBACK, IF_OPER_STATUS_OPERATIONAL, 1);
    return HOST_CHECK_DONE();
}
