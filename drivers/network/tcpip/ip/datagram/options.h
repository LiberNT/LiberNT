/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     UDP control message and interface selection contracts
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

#define UDP_MAX_SEND_MSG_SIZE (0xFFFF - sizeof(IPv4_HEADER) - sizeof(UDP_HEADER))
#define UDP_MAX_SEND_MSG_SIZE6 (0xFFFF - sizeof(UDP_HEADER))

NTSTATUS UDPLocatePktInfoInterface(const UDP_SEND_CONTROL *Control, PIP_INTERFACE *Interface);
NTSTATUS UDPRoutePktInfo(const UDP_SEND_CONTROL *Control, ULONG MulticastSelector, ULONG Flow, PIP_ADDRESS RemoteAddress,
                         BOOLEAN IsMulticast, BOOLEAN IsBroadcast, PIP_ADDRESS LocalAddress, PNEIGHBOR_CACHE_ENTRY *Route);
