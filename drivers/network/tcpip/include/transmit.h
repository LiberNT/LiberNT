/*
 * PROJECT:     LiberNT TCP/IP protocol driver
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     IPv4 transmission
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#pragma once

NTSTATUS IPSendDatagram(PIP_PACKET Packet, PNEIGHBOR_CACHE_ENTRY Neighbor);
NTSTATUS IPSendDatagramOnPath(PIP_PACKET Packet, PNEIGHBOR_CACHE_ENTRY Neighbor, ULONGLONG *PathId);
