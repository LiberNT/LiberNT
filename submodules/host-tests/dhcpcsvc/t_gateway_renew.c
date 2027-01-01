/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Test that a renewed lease keeps, replaces or drops the default route and the published gateway
 * COPYRIGHT:   Copyright 2026 xor2003 <xor2003@users.noreply.github.com>
 */

#include "client.h"

static VOID CheckRequest(PDHCP_ADAPTER Adapter, const struct dhcp_packet *Packet, const struct sockaddr_in *To)
{
    (void)Adapter;
    (void)Packet;
    (void)To;
    HOST_CHECK_MSG(FALSE, "a route update sends nothing");
}

int main(void)
{
    static struct client_lease Lease;
    PDHCP_ADAPTER Adapter;
    ULONG Gateway = 1;

    ResetClient();
    Adapter = BoundAdapter(&Lease, S_BOUND);
    Lease.lease = 60;
    Lease.options[DHO_ROUTERS].len = 4;
    Lease.options[DHO_ROUTERS].data = (u_int8_t *)&Gateway;

    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(LiveGateway == 1 && PublishedGateway == 1 && RouteCreates == 1 && RouteLifetime == 60);
    PublishedGateway = 0;
    Lease.lease = 120;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(RouteLifetime == 120 && RouteCreates == 1 && PublishedGateway == 1);
    LiveGateway = 0;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(LiveGateway == 1 && RouteCreates == 2);
    LiveGateway = 0;
    RouteCreateError = ERROR_ACCESS_DENIED;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(!Adapter->RouterMib.dwForwardNextHop && !PublishedGateway && Warnings == 1);
    RouteCreateError = NO_ERROR;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    Lease.lease = TIME_MAX;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(RouteLifetime == MAXULONG);
    Lease.options[DHO_ROUTERS].len = 3;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(LiveGateway == 1 && PublishedGateway == 1 && Warnings == 2);
    Lease.options[DHO_ROUTERS].len = 4;
    Gateway = 2;
    RouteDeleteError = ERROR_ACCESS_DENIED;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(Adapter->RouterMib.dwForwardNextHop == 1 && PublishedGateway == 1 && LiveGateway == 1);
    RouteDeleteError = NO_ERROR;
    RouteCreateError = ERROR_ACCESS_DENIED;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(!LiveGateway && !PublishedGateway && !Adapter->RouterMib.dwForwardNextHop);
    RouteCreateError = NO_ERROR;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(LiveGateway == 2 && PublishedGateway == 2);
    Lease.options[DHO_ROUTERS].len = 0;
    update_default_gateway(Adapter, &Lease, INTERFACE_KEY);
    HOST_CHECK(!LiveGateway && !PublishedGateway && !Adapter->RouterMib.dwForwardNextHop);
    return HOST_CHECK_DONE();
}
