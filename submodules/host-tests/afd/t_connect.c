/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     The socket driver: a socket gets its address and its peer, and keeps what the library stores with it
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include "socket.h"

int
main(void)
{
    ULONG Before;

    StartDriver();
    Before = HostPoolAllocations - HostPoolFrees;
    BadPage = NOWHERE;
    TestBinding();
    TestContext();
    TestConnecting();
    TestConnectEx();
    TestConnectBytes();
    HOST_CHECK_MSG(HostPoolAllocations - HostPoolFrees == Before, "%d blocks are left", (int)(HostPoolAllocations - HostPoolFrees - Before));
    return HOST_CHECK_DONE();
}
