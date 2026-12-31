/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The receive path of the socket driver: streams, their end, urgent bytes and datagrams
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

int
main(void)
{
    ULONG Before;

    StartDriver();
    Before = HostPoolAllocations - HostPoolFrees;
    TestEnding();
    TestUrgent();
    TestDatagram();
    TestStream();
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "%d blocks are left", (int)(HostPoolAllocations - HostPoolFrees - Before));
    return HOST_CHECK_DONE();
}
