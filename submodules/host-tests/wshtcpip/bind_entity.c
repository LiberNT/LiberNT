/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Pin that binding a socket names its transport entity without fetching the TDI entity list
 * COPYRIGHT:   Copyright 2026 Michael Burch <me@michaelburch.net>
 */

#include "helper.h"

static void CheckBind(INT Type, INT Protocol, DWORD Entity)
{
    PVOID Context = Open(AF_INET, Type, Protocol);

    HOST_CHECK(Context && Set(Context, IPPROTO_IP, IP_TTL, 12) == NO_ERROR);
    SentCount = 0;
    Bind(Context);
    HOST_CHECK(SentCount == 1 && Sent[0].Handle == ADDRESS_HANDLE && Sent[0].Entity == Entity);
    Bind(Context);
    HOST_CHECK(SentCount == 1);
    Close(Context);
}

int main(void)
{
    CheckBind(SOCK_DGRAM, IPPROTO_UDP, CL_TL_ENTITY);
    CheckBind(SOCK_STREAM, IPPROTO_TCP, CO_TL_ENTITY);
    CheckBind(SOCK_RAW, IPPROTO_ICMP, ER_ENTITY);
    CheckBind(SOCK_RAW, 0, CL_TL_ENTITY);
    HOST_CHECK(OpenHandles == 0 && OpenTables == 0);
    puts("bind names its transport entity without a list of the transports");
    return HOST_CHECK_DONE();
}
