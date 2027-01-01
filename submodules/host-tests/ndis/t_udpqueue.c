/*
 * PROJECT:     LiberNT host-native tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Queued UDP datagrams are charged to the receive window of their address object
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <ntddk.h>
#include "drivers/network/tcpip/include/udpqueue.h"
#include <hostrt.h>

int main(void)
{
    ULONG first = 0, second = 0, third = 0;
    HOST_CHECK(UDPChargeReceiveQueue(&first, 64, 48));
    HOST_CHECK(UDPChargeReceiveQueue(&first, 64, 17));
    HOST_CHECK(!UDPChargeReceiveQueue(&first, 64, 1));
    HOST_CHECK(UDPChargeReceiveQueue(&second, 64, 64));
    HOST_CHECK(!UDPChargeReceiveQueue(&second, 64, 1));
    HOST_CHECK(first == 65 && second == 64);
    second = 0;
    HOST_CHECK(UDPChargeReceiveQueue(&second, 64, 63));
    HOST_CHECK(UDPChargeReceiveQueue(&second, 64, 1));
    HOST_CHECK(!UDPChargeReceiveQueue(&second, 64, 1));
    HOST_CHECK(first == 65 && second == 64);
    HOST_CHECK(UDPChargeReceiveQueue(&third, 16, 100));
    HOST_CHECK(!UDPChargeReceiveQueue(&third, 16, 1));
    HOST_CHECK(third == 100);
    HOST_CHECK(!UDPChargeReceiveQueue(&first, 16, 1));
    first -= 65;
    HOST_CHECK(UDPChargeReceiveQueue(&first, 0, 32));
    HOST_CHECK(!UDPChargeReceiveQueue(&first, 0, 32));
    first = MAXULONG - 1;
    HOST_CHECK(!UDPChargeReceiveQueue(&first, MAXULONG, 2));
    HOST_CHECK(UDPChargeReceiveQueue(&first, MAXULONG, 1));
    HOST_CHECK(UDPReceiveCharge(0) == 1 && UDPReceiveCharge(1) == 1 && UDPReceiveCharge(48) == 48);
    return HOST_CHECK_DONE();
}
